val = 0xdf27f00000000
fbp = val & 0xFFFF
fbw = (val >> 16) & 0x3F
psm = (val >> 22) & 0x1F
print(f'display1 = 0x{val:016x}')
print(f'fbp = {fbp} (0x{fbp:04x})')
print(f'fbw = {fbw}')
print(f'psm = {psm}')
print()
print('frame:upload sourceFbp values seen: 5120, 5330, 5260')
print(f'display fbp={fbp} does NOT match any sourceFbp -> reading black framebuffer')
