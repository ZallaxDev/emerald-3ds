"""Pillow pixel access shared by the voxel generators and verifier."""

from PIL import Image


def image_pixels(image):
    """Return every pixel in row order, including repeats and all channels."""
    flatten = getattr(image, "get_flattened_data", None)
    if flatten is not None:
        return flatten()
    # Older supported Pillow versions only provide getdata.
    return tuple(image.getdata())

# Alpha threshold and RGB channel extraction are done by Pillow's C core
# instead of calling getpixel() for each Python-level (x, y) coordinate.
_ALPHA_OPAQUE_128 = [0] * 128 + [255] * 128


def opaque_bottom(image):
    """Exclusive bottom row of alpha >= 128, as the old max(y) scan returned.

    Preserve the former ValueError for an image with no qualifying pixels.
    """
    box = image.getchannel("A").point(_ALPHA_OPAQUE_128).getbbox()
    if box is None:
        raise ValueError("max() arg is an empty sequence")
    return box[3]


def rgb_palette(image):
    """Distinct first-three-channel colours, ignoring alpha as before."""
    return {pixel[:3] for pixel in image_pixels(image)}

def unowned_mask(width, height, owned):
    """255 on every pixel outside ownership, 0 on each owned pixel."""
    mask = Image.new("L", (width, height), 255)
    pixels = mask.load()
    for x, y in owned:
        # Membership in the previous in-bounds pixel scan ignored these.
        if 0 <= x < width and 0 <= y < height:
            pixels[x, y] = 0
    return mask


def clear_masked_pixels(image, mask):
    """Copy the drawing, clearing exactly the selected pixels to RGBA zero.

    Use an opaque binary mask (not the image's alpha); even transparent RGB
    values of owned pixels are preserved exactly. Pixels outside the judged
    rectangle stay untouched, as with the original coordinate loop.
    """
    out = image.copy()
    width, height = mask.size
    if image.mode == "RGBA" and width <= out.width and height <= out.height:
        out.paste((0, 0, 0, 0), (0, 0, width, height), mask)
    else:
        # Preserve the previous PixelAccess behavior for unexpected modes
        # or mismatched art dimensions, including out-of-range errors.
        selected = mask.load()
        pixels = out.load()
        for y in range(height):
            for x in range(width):
                if selected[x, y]:
                    pixels[x, y] = (0, 0, 0, 0)
    return out
