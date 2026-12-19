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
	got := allocBuffer(func(size int) []byte {
		gotSize = size
		return want
	}, func(size int) []byte {
		t.Fatal("default allocator called")
		return nil
	}, len(want))
	if gotSize != len(want) {
		t.Errorf("custom allocator got size %d; want %d", gotSize, len(want))
	}
	if &got[0] != &want[0] {
		t.Error("allocBuffer did not return the custom buffer")
	}
}

func TestAllocBufferDefault(t *testing.T) {
	want := make([]byte, 16)
	var gotSize int
	got := allocBuffer(nil, func(size int) []byte {
		gotSize = size
		return want
	}, len(want))
	if gotSize != len(want) {
		t.Errorf("default allocator got size %d; want %d", gotSize, len(want))
	}
	if &got[0] != &want[0] {
		t.Error("allocBuffer did not return the default buffer")
	}
}
