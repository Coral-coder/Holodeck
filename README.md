# Holodeck

A holiday projection show for a Raspberry Pi (4 or 5) on stock Raspberry Pi OS Lite, 64-bit.

- **Show:** a turning 3D Christmas tree with light shows, garland, star and presents, snow, Santa's sleigh flying by, shooting stars, a Snowflakes scene and a Fireworks scene with a New Year countdown.
- **Photo ornaments:** photos you add become baubles on the tree, and now and then one floats out front.
- **Videos:** short clips play in the playlist, with snow over them if you like.
- **Keystone:** drag the four corners from the control page; the picture warps to sit square on the wall.
- **Control page:** scan the QR code on the wall. No network yet? The wall shows a setup Wi-Fi code first.

Image: Actions, "Build Pi image". Code: `renderer/` (C, SDL2, GLES 3), `web/` (control page), `image/` (image build).
