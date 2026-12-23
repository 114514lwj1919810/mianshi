"""Generate six replaceable, opaque 480px digit-card resources."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

destination = Path(__file__).resolve().parent / 'number-cards'
destination.mkdir(exist_ok=True)
font = ImageFont.truetype('C:/Windows/Fonts/arialbd.ttf', 320)
for number in range(1, 7):
    card = Image.new('RGB', (480, 480), 'white')
    draw = ImageDraw.Draw(card)
    text = str(number)
    box = draw.textbbox((0, 0), text, font=font)
    draw.text(((480 - box[2] + box[0]) / 2 - box[0],
               (480 - box[3] + box[1]) / 2 - box[1]), text, font=font, fill='black')
    card.save(destination / f'number_{number}.bmp')
