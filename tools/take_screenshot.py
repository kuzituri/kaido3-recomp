from PIL import ImageGrab
import sys
img = ImageGrab.grab()
name = sys.argv[1] if len(sys.argv) > 1 else 'screenshot_kaido.png'
img.save(name)
print(f"Screenshot saved: {name} {img.size}")
