package espradio

import (
	"testing"
	"unsafe"
)

var arenaTestMem []uint64

// Two regions that touch must still act as two regions.
func TestArenaRegions(t *testing.T) {
	const region = 4096
	arenaTestMem = make([]uint64, 2*region/8)
	mem := unsafe.Slice((*byte)(unsafe.Pointer(&arenaTestMem[0])), 2*region)
	base := uintptr(unsafe.Pointer(&mem[0]))
	arenaAddForTest(mem[:region])
	arenaAddForTest(mem[region:])

	if used, capacity := arenaStats(); used != 0 || capacity != 2*region {
		t.Fatalf("got used %d capacity %d; want 0 and %d", used, capacity, 2*region)
	}

	for _, order := range []string{"forward", "backward", "odd first"} {
		var ps []unsafe.Pointer
		var inFirst, inSecond int
		for {
			p := arenaAllocForTest(200)
			if p == nil {
				break
			}
			start := uintptr(p) - base
			switch {
			case start+200 <= region:
				inFirst++
			case start >= region && start+200 <= 2*region:
				inSecond++
			default:
				t.Fatalf("block at %d is outside a region", start)
			}
			ps = append(ps, p)
		}
		if inFirst == 0 || inFirst != inSecond {
			t.Errorf("%s: got %d and %d blocks; want the same number in each region", order, inFirst, inSecond)
		}

		switch order {
		case "forward":
			for _, p := range ps {
				arenaFreeForTest(p)
			}
		case "backward":
			for i := len(ps) - 1; i >= 0; i-- {
				arenaFreeForTest(ps[i])
			}
		case "odd first":
			for i := 1; i < len(ps); i += 2 {
				arenaFreeForTest(ps[i])
			}
			for i := 0; i < len(ps); i += 2 {
				arenaFreeForTest(ps[i])
			}
		}
		if used, _ := arenaStats(); used != 0 {
			t.Errorf("%s: got %d bytes used after free; want 0", order, used)
		}

		// Free blocks merge inside a region but not across two.
		if p := arenaAllocForTest(region); p != nil {
			t.Errorf("%s: got a block larger than a region", order)
		}
		a, b := arenaAllocForTest(region-64), arenaAllocForTest(region-64)
		if a == nil || b == nil {
			t.Errorf("%s: free blocks did not merge", order)
		}
		arenaFreeForTest(a)
		arenaFreeForTest(b)
	}

	var other [64]byte
	arenaFreeForTest(unsafe.Pointer(&other[32]))
	if used, capacity := arenaStats(); used != 0 || capacity != 2*region {
		t.Errorf("a pointer outside the arena changed it: used %d capacity %d", used, capacity)
	}
}
