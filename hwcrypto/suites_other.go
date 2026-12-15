//go:build !esp32 && !esp32c3 && !esp32s3 && !esp32c6 && !esp32c5

package hwcrypto

import (
	"hash"

	"github.com/soypat/lcrypto/aesgcm"
	"github.com/soypat/lcrypto/sha256"
	"github.com/soypat/lcrypto/sha512"
	"github.com/soypat/lneto/crypto/tlsauto"
)

// TLSAES128GCMSHA256 returns the TLS_AES_128_GCM_SHA256 suite, RFC 8446 B.4.
func TLSAES128GCMSHA256() tlsauto.Suite {
	return tlsauto.Suite{
		ID:     0x1301,
		KeyLen: 16,
		AEAD:   [2]tlsauto.AEADCipher{new(aesgcm.Cipher), new(aesgcm.Cipher)},
		Hash:   [2]hash.Hash{sha256.New(), sha256.New()},
	}
}

// TLSAES256GCMSHA384 returns the TLS_AES_256_GCM_SHA384 suite, RFC 8446 B.4.
func TLSAES256GCMSHA384() tlsauto.Suite {
	return tlsauto.Suite{
		ID:     0x1302,
		KeyLen: 32,
		AEAD:   [2]tlsauto.AEADCipher{new(aesgcm.Cipher), new(aesgcm.Cipher)},
		Hash:   [2]hash.Hash{sha512.New384(), sha512.New384()},
	}
}
