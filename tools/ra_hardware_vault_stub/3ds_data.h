#ifndef RA_HARDWARE_VAULT_TEST_DATA_H
#define RA_HARDWARE_VAULT_TEST_DATA_H
/* Only the diagnostic's newly-created scratch folder. Never the game dir. */
const char *RaHardwareVaultDirectory(void);
#define CTR_DATA_DIR RaHardwareVaultDirectory()
#endif
