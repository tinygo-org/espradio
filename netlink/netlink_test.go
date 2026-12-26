package netlink

import (
	"context"
	"net"
	"net/netip"
	"testing"
	"time"

	"github.com/soypat/lneto/crypto/tlsauto"
	"github.com/soypat/lneto/tcp/rto"
	"github.com/soypat/lneto/x/xnet"
	nl "tinygo.org/x/drivers/netlink"
	"tinygo.org/x/espradio"
)

func TestNetConnectMissingSSID(t *testing.T) {
	var e Esplink
	err := e.NetConnect(&nl.ConnectParams{})
	if err != nl.ErrMissingSSID {
		t.Errorf("NetConnect with empty SSID = %v; want ErrMissingSSID", err)
	}
}

func TestGetHostByNameEmpty(t *testing.T) {
	var e Esplink
	_, err := e.GetHostByName("")
	if err == nil {
		t.Error("GetHostByName(\"\") = nil error; want error")
	}
}

func TestGetHostByNameIPv4(t *testing.T) {
	tests := []struct {
		input string
		want  string
	}{
		{"192.168.1.1", "192.168.1.1"},
		{"10.0.0.1", "10.0.0.1"},
		{"0.0.0.0", "0.0.0.0"},
	}
	var e Esplink
	for _, tt := range tests {
		got, err := e.GetHostByName(tt.input)
		if err != nil {
			t.Errorf("GetHostByName(%q) error = %v; want nil", tt.input, err)
			continue
		}
		if got.String() != tt.want {
			t.Errorf("GetHostByName(%q) = %v; want %v", tt.input, got.String(), tt.want)
		}
	}
}

func TestGetHostByNameInvalidIPv4(t *testing.T) {
	var e Esplink
	_, err := e.GetHostByName("999.999.999.999")
	if err == nil {
		t.Error("GetHostByName(\"999.999.999.999\") = nil error; want parse error")
	}
}

func TestAPParamsWithDefaultsEmpty(t *testing.T) {
	got := APConnectParams{}.withDefaults()
	if want := netip.MustParseAddr("192.168.4.1"); got.StaticAddr != want {
		t.Errorf("StaticAddr = %v; want %v", got.StaticAddr, want)
	}
	if got.Hostname != defaultHostname {
		t.Errorf("Hostname = %q; want %q", got.Hostname, defaultHostname)
	}
	if got.PassivePeers != 64 {
		t.Errorf("PassivePeers = %d; want 64", got.PassivePeers)
	}
}

func TestAPParamsWithDefaultsHostnameFromSSID(t *testing.T) {
	got := APConnectParams{
		APConfig: espradio.APConfig{SSID: "my-network"},
	}.withDefaults()
	if got.Hostname != "my-network" {
		t.Errorf("Hostname = %q; want %q", got.Hostname, "my-network")
	}
}

func TestAPParamsWithDefaultsPreservesValues(t *testing.T) {
	in := APConnectParams{
		APConfig:     espradio.APConfig{SSID: "ssid"},
		StaticAddr:   netip.MustParseAddr("10.0.0.1"),
		Hostname:     "explicit-host",
		PassivePeers: 16,
	}
	got := in.withDefaults()
	if got.StaticAddr != in.StaticAddr {
		t.Errorf("StaticAddr = %v; want %v", got.StaticAddr, in.StaticAddr)
	}
	if got.Hostname != in.Hostname {
		t.Errorf("Hostname = %q; want %q", got.Hostname, in.Hostname)
	}
	if got.PassivePeers != in.PassivePeers {
		t.Errorf("PassivePeers = %d; want %d", got.PassivePeers, in.PassivePeers)
	}
}

func TestAPParamsWithDefaultsRejectsIPv6(t *testing.T) {
	// A non-IPv4 StaticAddr must be replaced with the IPv4 default.
	got := APConnectParams{
		StaticAddr: netip.MustParseAddr("fe80::1"),
	}.withDefaults()
	if want := netip.MustParseAddr("192.168.4.1"); got.StaticAddr != want {
		t.Errorf("StaticAddr = %v; want %v", got.StaticAddr, want)
	}
}

func TestParseIPLiteral(t *testing.T) {
	tests := []struct {
		input   string
		literal bool
		wantErr bool
	}{
		{"192.168.1.1", true, false},
		{"fe80::1", true, false},
		{"999.999.999.999", true, true},
		{"9gag.com", false, false},
		{"1e100.net", false, false},
		{"example.com", false, false},
	}
	for _, tt := range tests {
		_, literal, err := parseIPLiteral(tt.input)
		if literal != tt.literal || (err != nil) != tt.wantErr {
			t.Errorf("parseIPLiteral(%q) = %v, %v; want literal %v, error %v", tt.input, literal, err, tt.literal, tt.wantErr)
		}
	}
}

func TestAPParamsWithDefaultsDHCPSubnet(t *testing.T) {
	got := APConnectParams{}.withDefaults()
	if want := netip.MustParsePrefix("192.168.4.0/24"); got.DHCPSubnet != want {
		t.Errorf("DHCPSubnet = %v; want %v", got.DHCPSubnet, want)
	}
	got = APConnectParams{StaticAddr: netip.MustParseAddr("10.0.0.1")}.withDefaults()
	if want := netip.MustParsePrefix("10.0.0.0/24"); got.DHCPSubnet != want {
		t.Errorf("DHCPSubnet = %v; want %v", got.DHCPSubnet, want)
	}
}

func TestTCPConfigApply(t *testing.T) {
	def := xnet.TCPPoolConfig{PoolSize: 4, QueueSize: 4, TxBufSize: 4096, RxBufSize: 1024}
	if got := (TCPConfig{}).apply(def); got.PoolSize != 4 || got.QueueSize != 4 || got.TxBufSize != 4096 || got.RxBufSize != 1024 {
		t.Errorf("zero TCPConfig changed defaults: %+v", got)
	}
	got := TCPConfig{PoolSize: 1, TxBufSize: 2048}.apply(def)
	if got.PoolSize != 1 || got.QueueSize != 4 || got.TxBufSize != 2048 || got.RxBufSize != 1024 {
		t.Errorf("partial TCPConfig: %+v", got)
	}
}

func TestTLSDialWithoutConfig(t *testing.T) {
	var e Esplink
	if _, err := e.tls.DialTLS(context.Background(), nil, "example.com"); err != errNoTLSConfig {
		t.Errorf("DialTLS without TLS config = %v; want errNoTLSConfig", err)
	}
}

func TestTLSDialBusy(t *testing.T) {
	var e Esplink
	UseTLS(&e, &tlsauto.Config{}, tlsauto.ConnResources{})
	e.tls.open = true
	if _, err := e.tls.DialTLS(context.Background(), nil, "example.com"); err != errTLSBusy {
		t.Errorf("DialTLS while open = %v; want errTLSBusy", err)
	}
}

func TestTLSDialNoBuffered(t *testing.T) {
	var e Esplink
	UseTLS(&e, &tlsauto.Config{}, tlsauto.ConnResources{})
	if _, err := e.tls.DialTLS(context.Background(), nil, "example.com"); err != errTLSNoBuffered {
		t.Errorf("DialTLS over plain conn = %v; want errTLSNoBuffered", err)
	}
	if e.tls.open {
		t.Error("DialTLS kept the dialer open after failing")
	}
}

func TestTLSConnCloseReleases(t *testing.T) {
	var e Esplink
	UseTLS(&e, &tlsauto.Config{}, tlsauto.ConnResources{})
	e.tls.open = true
	c := &tlsConn{d: &e.tls}
	c.Close()
	if e.tls.open {
		t.Error("Close kept the dialer open")
	}
	if err := c.Close(); err != nil {
		t.Errorf("second Close = %v; want nil", err)
	}
	if _, err := c.Read(nil); err != net.ErrClosed {
		t.Errorf("Read after Close = %v; want net.ErrClosed", err)
	}
}

func TestAPPoolUsesRTOTimer(t *testing.T) {
	newPolicy := apTCPPoolConfig().NewPolicy
	if newPolicy == nil {
		t.Fatal("AP TCP pool NewPolicy is nil")
	}
	if _, ok := newPolicy().(*rto.Timer); !ok {
		t.Fatalf("AP TCP pool NewPolicy returned %T; want *rto.Timer", newPolicy())
	}
}

func TestNewRTOTimer(t *testing.T) {
	a, ok := newRTOTimer().(*rto.Timer)
	if !ok {
		t.Fatalf("newRTOTimer returned %T; want *rto.Timer", newRTOTimer())
	}
	if got := a.CurrentRTO(); got != time.Second {
		t.Errorf("CurrentRTO = %v; want 1s, the initial RTO of a configured timer", got)
	}
	if b, _ := newRTOTimer().(*rto.Timer); b == a {
		t.Error("newRTOTimer returned the same timer twice, but each conn needs its own")
	}
}

func TestUseTLSDefaultKeyExchanges(t *testing.T) {
	var e Esplink
	UseTLS(&e, &tlsauto.Config{}, tlsauto.ConnResources{})
	ke := e.tls.res.KeyExchanges
	if len(ke) != 2 || ke[0].ID != 0x11EC || ke[1].ID != 0x001D {
		t.Fatalf("default key exchanges = %+v; want X25519MLKEM768 then X25519", ke)
	}
	for _, k := range ke {
		if k.ID == 0x0017 {
			t.Error("P256 is offered by default")
		}
	}
}
