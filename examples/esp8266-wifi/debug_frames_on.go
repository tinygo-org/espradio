//go:build esp8266_frames

package main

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
