"""Generate the Shunlu app icon (multi-resolution .ico) and a README logo."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent


def lerp(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def render(size: int) -> Image.Image:
    scale = 4
    n = size * scale
    # Diagonal coral -> orange gradient.
    grad = Image.new("RGB", (n, n))
    px = grad.load()
    a, b = (255, 93, 93), (255, 139, 74)
    for y in range(n):
        for x in range(n):
            px[x, y] = lerp(a, b, min(1.0, (x * 0.45 + y * 0.55) / n))
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, n - 1, n - 1), radius=int(n * 0.225), fill=255)
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    img.paste(grad, (0, 0), mask)

    # Soft top-left sheen.
    sheen = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sheen)
    sd.ellipse((-n * 0.35, -n * 0.55, n * 0.75, n * 0.45), fill=(255, 255, 255, 38))
    sheen.putalpha(Image.composite(sheen.getchannel("A"), Image.new("L", (n, n), 0), mask))
    img = Image.alpha_composite(img, sheen.filter(ImageFilter.GaussianBlur(n * 0.045)))

    # White lightning bolt.
    bolt = [
        (0.575, 0.145), (0.315, 0.555), (0.485, 0.555),
        (0.405, 0.865), (0.705, 0.455), (0.530, 0.455),
    ]
    layer = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(layer).polygon([(x * n, y * n) for x, y in bolt], fill=(255, 255, 255, 255))
    # Subtle drop shadow under the bolt.
    shadow = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).polygon([(x * n + n * 0.016, y * n + n * 0.028) for x, y in bolt], fill=(70, 18, 8, 80))
    img = Image.alpha_composite(img, shadow.filter(ImageFilter.GaussianBlur(n * 0.028)))
    img = Image.alpha_composite(img, layer)
    return img.resize((size, size), Image.LANCZOS)


def main():
    sizes = [256, 128, 64, 48, 32, 24, 16]
    master = render(256)
    src = ROOT / "src"
    assets = ROOT / "assets"
    src.mkdir(exist_ok=True)
    assets.mkdir(exist_ok=True)
    master.save(assets / "logo_256.png")
    master.save(src / "app.ico", format="ICO", sizes=[(s, s) for s in sizes])
    render(1024).save(assets / "logo_1024.png")
    print("wrote", src / "app.ico", "and", assets / "logo_256.png", "and", assets / "logo_1024.png")


if __name__ == "__main__":
    main()
