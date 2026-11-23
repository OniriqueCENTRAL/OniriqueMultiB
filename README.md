# ONIRIQUE MULTI-B (JUCE 8 / VST3, AU)

Le MULTIBAND de VOCALBOX, seul : compresseur optique 4 bandes (LOW / LO-MID / HI-MID / HIGH, coupures Linkwitz-Riley
24 dB/oct, somme plate). Par bande : THRESHOLD, GAIN, SOLO ; pour toutes : ATTACK, RELEASE, OUTPUT. L'écran est celui de
VOCALBOX : spectre de sortie, niveau et seuil de chaque bande (glisser), réduction en rideau, coupures à glisser.
En bas, comme F76 et L2A : OVERSAMPLING (OFF / 2x / 4x / 8x, latence déclarée), MIX (son direct en phase), réduction.

Le moteur (Source/dsp/MultibandOpto.h) est celui de VOCALBOX, sans changement ; la base (barre, presets A/B/C, licence,
fenêtre, CI) est celle de F76. Banc : `SoloBench` (MIX 0 et BYPASS exacts, somme plate, compression par bande, SOLO,
chaque suréchantillonnage). Chaque envoi sur `main` compile Mac et Windows, passe le banc et publie dans ONIRIQUE CENTRAL.
