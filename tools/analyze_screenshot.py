from PIL import Image
import sys

# Load the latest screenshot
img = Image.open('screenshot_kaido.png').convert('RGB')
width, height = img.size
print(f"Screenshot size: {width}x{height}")

# Sample pixels to check for non-black content
# Check the center area where the game window should be
non_black_count = 0
total_samples = 0
for y in range(0, height, 10):
    for x in range(0, width, 10):
        r, g, b = img.getpixel((x, y))
        total_samples += 1
        if r > 10 or g > 10 or b > 10:
            non_black_count += 1

print(f"Non-black pixels: {non_black_count}/{total_samples} ({100.0 * non_black_count / total_samples:.1f}%)")

# Check specific region where game window might be (center)
game_region_non_black = 0
game_region_total = 0
for y in range(200, 700, 5):
    for x in range(500, 1400, 5):
        r, g, b = img.getpixel((x, y))
        game_region_total += 1
        if r > 10 or g > 10 or b > 10:
            game_region_non_black += 1

print(f"Game region (500-1400, 200-700): {game_region_non_black}/{game_region_total} ({100.0 * game_region_non_black / game_region_total:.1f}%)")

# Find brightest pixel
max_brightness = 0
max_pos = (0, 0)
for y in range(0, height, 2):
    for x in range(0, width, 2):
        r, g, b = img.getpixel((x, y))
        brightness = max(r, g, b)
        if brightness > max_brightness:
            max_brightness = brightness
            max_pos = (x, y)

print(f"Max brightness: {max_brightness} at {max_pos}")
