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

func TestCheckArenaPool(t *testing.T) {
	pool := make([]byte, minArenaPool)
	tests := []struct {
		pool []byte
		want error
	}{
		{nil, nil},
		{pool[:0], nil},
		{pool[:1], ErrArenaPoolTooSmall},
		{pool[:minArenaPool-1], ErrArenaPoolTooSmall},
		{pool, nil},
	}
	for _, tt := range tests {
		if got := checkArenaPool(tt.pool); got != tt.want {
			t.Errorf("%d bytes: got %v, want %v", len(tt.pool), got, tt.want)
		}
	}
}
