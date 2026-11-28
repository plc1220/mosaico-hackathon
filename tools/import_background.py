"""Crop a local picture for Windowsill's My picture background."""

import argparse
import os
from pathlib import Path
import tempfile

from PIL import Image, ImageOps, UnidentifiedImageError

IMAGE_DIR = Path(__file__).resolve().parents[1] / "components/app_hello/ui/images"
SIZE = (480, 480)


def import_image(source: Path, destination: Path) -> None:
    with Image.open(source) as image:
        upright = ImageOps.exif_transpose(image)
        fitted = ImageOps.fit(upright.convert("RGBA"), SIZE, method=Image.Resampling.LANCZOS)
        opaque = Image.new("RGB", SIZE, "#101314")
        opaque.paste(fitted, mask=fitted.getchannel("A"))

    # GSP may be compiling the same project while this asset is being prepared.
    with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=".png", delete=False) as tmp:
        temporary = Path(tmp.name)
    try:
        opaque.save(temporary, format="PNG", optimize=True)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("picture", type=Path, help="Source image, for example a JPEG or PNG.")
    parser.add_argument("--output", type=Path, default=IMAGE_DIR / "custom.png",
                        help="Optional PNG output path for a preview.")
    args = parser.parse_args()
    if args.picture.resolve() == args.output.resolve():
        parser.error("Choose a source path different from the prepared background.")
    try:
        import_image(args.picture, args.output)
    except (OSError, ValueError, UnidentifiedImageError, Image.DecompressionBombError) as exc:
        parser.exit(1, f"Could not import picture: {exc}\n")
    print(f"Prepared {args.output} (480 × 480).")


if __name__ == "__main__":
    main()
