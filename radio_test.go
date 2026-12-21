package espradio

import (
	"testing"
)

func TestLogLevelString(t *testing.T) {
	tests := []struct {
		level    LogLevel
		expected string
	}{
		{LogLevelNone, "NONE"},
		{LogLevelError, "ERROR"},
		{LogLevelWarning, "WARN"},
		{LogLevelInfo, "INFO"},
		{LogLevelDebug, "DEBUG"},
		{LogLevelVerbose, "VERBOSE"},
		{LogLevel(99), "?"},
	}

	for _, tt := range tests {
		if got := tt.level.String(); got != tt.expected {
			t.Errorf("LogLevel(%d).String() = %v; want %v", tt.level, got, tt.expected)
		}
	}
}

func TestBoolToInt(t *testing.T) {
	if got := boolToInt(true); got != 1 {
		t.Errorf("boolToInt(true) = %v; want 1", got)
	}
	if got := boolToInt(false); got != 0 {
		t.Errorf("boolToInt(false) = %v; want 0", got)
	}
}

func TestAllocBufferCustom(t *testing.T) {
	want := make([]byte, 24)
	var gotSize int
	got, err := allocBuffer(func(size int) []byte {
		gotSize = size
		return want
	}, func(size int) []byte {
		t.Fatal("default allocator called")
		return nil
	}, len(want))
	if err != nil {
		t.Fatalf("allocBuffer error = %v; want nil", err)
	}
	if gotSize != len(want) {
		t.Errorf("custom allocator got size %d; want %d", gotSize, len(want))
	}
	if &got[0] != &want[0] {
		t.Error("allocBuffer did not return the custom buffer")
	}
}

func TestAllocBufferDefault(t *testing.T) {
	want := make([]byte, 16)
	// Default allocators may clamp, as ESP32 does to its linker arena region.
	buf := want[:8]
	var gotSize int
	got, err := allocBuffer(nil, func(size int) []byte {
		gotSize = size
		return buf
	}, len(want))
	if err != nil {
		t.Fatalf("allocBuffer error = %v; want nil", err)
	}
	if gotSize != len(want) {
		t.Errorf("default allocator got size %d; want %d", gotSize, len(want))
	}
	if &got[0] != &buf[0] {
		t.Error("allocBuffer did not return the default buffer")
	}
}

func TestAllocBufferInvalid(t *testing.T) {
	tests := []struct {
		name  string
		alloc func(size int) []byte
	}{
		{"nil", func(size int) []byte { return nil }},
		{"short", func(size int) []byte { return make([]byte, 8) }},
	}
	for _, tt := range tests {
		got, err := allocBuffer(tt.alloc, func(size int) []byte {
			t.Fatal("default allocator called")
			return nil
		}, 16)
		if err != ErrAllocSize {
			t.Errorf("%s: error = %v; want ErrAllocSize", tt.name, err)
		}
		if got != nil {
			t.Errorf("%s: buffer = %v; want nil", tt.name, got)
		}
	}
}

func TestRxRingAligned(t *testing.T) {
	if !rxRingAligned(make([]byte, 8)) {
		t.Fatal("aligned buffer reported misaligned")
	}
	if rxRingAligned(make([]byte, 9)[1:]) {
		t.Fatal("misaligned buffer reported aligned")
	}
}
