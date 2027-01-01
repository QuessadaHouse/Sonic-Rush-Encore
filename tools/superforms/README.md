# Encore private superform model preparation

The model retargeting source in reference/ is from MIT-licensed SanicSlopball/SonicRushTrilogy, commit dc5b3a56bbb28b108d1af8e8ef7f21177146788e. The full MIT license is included. It is not the Sonic Rush EX BPS patch.

Requires a matching local Python and NumPy installation. Input must be the player's verified clean USA ROM. This tool never writes the ROM, downloads data, or modifies saves. The four output model packs and original result pose are cartridge-derived and private; do not distribute them. For QA, use a brand-new output directory. The current runtime uses sr_super_son.bin and sr_super_blz.bin; the easy variants are generated for future validation only. This tool is not yet integrated into the public launcher.

Usage: python -B tools/superforms/generate.py PATH_TO_OWN_ROM NEW_PRIVATE_DIRECTORY

For the current embedded Python 3.13 private QA fixture, use --numpy-path with a compatible existing local dependency folder.