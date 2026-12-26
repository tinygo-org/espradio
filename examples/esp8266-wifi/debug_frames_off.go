//go:build !esp8266_frames

package main

func debugFrameRX(frame []byte)        {}
func debugFrameTX(frame []byte)        {}
func logRuntimeState(tag string)       {}
func debugMsg(msg string)              {}
func debugErr(label string, err error) {}
