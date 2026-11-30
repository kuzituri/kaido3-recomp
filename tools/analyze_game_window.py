from PIL import Image

img1 = Image.open('screenshot_kaido1.png').convert('RGB')
img2 = Image.open('screenshot_kaido2.png').convert('RGB')

width, height = img1.size

# Game window area based on the screenshot
game_left, game_top = 630, 245
game_right, game_bottom = 1270, 705

diff_count = 0
total = 0
for y in range(game_top, game_bottom, 2):
    for x in range(game_left, game_right, 2):
        p1 = img1.getpixel((x, y))
        p2 = img2.getpixel((x, y))
        total += 1
        if abs(p1[0] - p2[0]) > 5 or abs(p1[1] - p2[1]) > 5 or abs(p1[2] - p2[2]) > 5:
            diff_count += 1
print(f"Game window changed pixels: {diff_count}/{total} ({100.0 * diff_count / total:.1f}%)")

# Check non-black in game window
non_black = 0
total2 = 0
for y in range(game_top, game_bottom, 2):
    for x in range(game_left, game_right, 2):
        r, g, b = img1.getpixel((x, y))
        total2 += 1
        if r > 10 or g > 10 or b > 10:
            non_black += 1
print(f"Game window non-black: {non_black}/{total2} ({100.0 * non_black / total2:.1f}%)")
