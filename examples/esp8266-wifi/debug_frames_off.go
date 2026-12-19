//go:build !esp8266_frames

package main

func debugFrameRX(frame []byte) {}
func debugFrameTX(frame []byte) {}
