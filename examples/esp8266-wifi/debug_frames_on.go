//go:build esp8266_frames

package main

import "runtime"

var debugFrameRXCount int
var debugFrameTXCount int

const debugFrameLogLimit = 400
const debugFrameMaxBytes = 96

func printDebugFrame(dir string, count int, frame []byte) {
	print(dir, " ", count, " len=", len(frame), " type=", frameEtherType(frame))
	n := len(frame)
	if n > debugFrameMaxBytes {
		n = debugFrameMaxBytes
	}
	for i := 0; i < n; i++ {
		print(" ", frame[i])
	}
	println()
}

func debugFrameRX(frame []byte) {
	debugFrameRXCount++
	if debugFrameRXCount <= debugFrameLogLimit {
		printDebugFrame("RX", debugFrameRXCount, frame)
	}
}

func debugFrameTX(frame []byte) {
	debugFrameTXCount++
	if debugFrameTXCount <= debugFrameLogLimit {
		printDebugFrame("TX", debugFrameTXCount, frame)
	}
}

func frameEtherType(frame []byte) uint16 {
	if len(frame) < 14 {
		return 0
	}
	return uint16(frame[12])<<8 | uint16(frame[13])
}

func logRuntimeState(tag string) {
	runtime.ReadMemStats(&runtimeStats)
	println(tag, "alloc", uint32(runtimeStats.Alloc), "total", uint32(runtimeStats.TotalAlloc),
		"sys", uint32(runtimeStats.Sys), "heapObj", uint32(runtimeStats.HeapObjects),
		"mallocs", uint32(runtimeStats.Mallocs), "frees", uint32(runtimeStats.Frees),
		"numGC", uint32(runtimeStats.NumGC), "goroutines", uint32(runtime.NumGoroutine()))
}

func debugMsg(msg string) {
	println(msg)
}

func debugErr(label string, err error) {
	println(label, err.Error())
}
