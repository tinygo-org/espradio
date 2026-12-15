//go:build esp32 || esp32c3 || esp32s3 || esp32c6 || esp32c5

package hwcrypto

// AES encrypts single 16 byte blocks with a 16 byte (AES-128) or 32 byte
// (AES-256) key on the AES accelerator. Its zero value is unkeyed.
type AES struct {
	hw    hwAES
	keyed bool
}

// SetKey installs a 16 or 32 byte key.
func (a *AES) SetKey(key []byte) error {
	a.Zeroize()
	if len(key) != 16 && len(key) != 32 {
		return errKeySize
	}
	a.hw.setKey(key)
	a.keyed = true
	return nil
}

// Encrypt encrypts src into dst. They may be the same array. It panics if a is
// unkeyed.
func (a *AES) Encrypt(dst, src *[16]byte) {
	if !a.keyed {
		panic("hwcrypto: Encrypt before SetKey")
	}
	a.hw.begin()
	a.hw.encrypt(dst, src)
	a.hw.end()
}

func (a *AES) Zeroize() {
	a.hw.zeroize()
	a.keyed = false
}
