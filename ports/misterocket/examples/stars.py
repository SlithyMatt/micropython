# Catch the falling stars: an example of graphics, sprites, sound and the controller.
#
# LEFT and RIGHT move the basket, and START begins a new game. Ctrl-C goes back to the prompt.
#
# The data disk in the releases has it already: start it with "import stars". If you change
# it, compile it with mpy-cross and put stars.mpy on the disk, as the README describes.
# stars.py works too, but takes much longer to start.

import misterocket as m

# The sprites, with a hexadecimal digit for each pixel. 0 is transparent.
STAR = (
    "0000000110000000"
    "0000000110000000"
    "0000001111000000"
    "0000001221000000"
    "0000011221100000"
    "1111111221111111"
    "0112222222222110"
    "0011222222221100"
    "0001122222211000"
    "0000112222110000"
    "0000122222210000"
    "0001122112211000"
    "0001221111221000"
    "0011211001121100"
    "0011100000011100"
    "0110000000000110"
)
BASKET = (
    "33333333333333333333333333333333"
    "34444444444444444444444444444443"
    "33333333333333333333333333333333"
    "03443344334433443344334433443340"
    "03443344334433443344334433443340"
    "03334433443344334433443344334430"
    "00334433443344334433443344334400"
    "00443344334433443344334433443300"
    "00443344334433443344334433443300"
    "00033443344334433443344334433000"
    "00033443344334433443344334433000"
    "00044334433443344334433443344000"
    "00004334433443344334433443340000"
    "00003443344334433443344334430000"
    "00003333333333333333333333330000"
    "00000333333333333333333333300000"
)

# Addresses in video memory, after the bitmap
STAR_AT = 0x13000
BASKET_AT = 0x13080

COUNT = 3  # stars falling at once
LANE = 96  # each star has its own part of the screen, so they never touch each other
FLOOR = 216
TUNE = (60, 62, 64, 67, 69, 72, 74, 76)

seeds = [1, 1]


def rand(n):
    # A number from 0 to n - 1. There is no random module, and numbers over 8191 are slow.
    a, b = seeds
    seeds[0] = a = a * 29 % 251
    seeds[1] = b = b * 31 % 241
    return (a * 30 + b) % n


def load_sprite(address, digits, width):
    # A row at a time, with two pixels in each byte
    for i in range(16):
        row = int(digits[i * width : (i + 1) * width], 16)
        m.vram_write(address + i * width // 2, row.to_bytes(width // 2, "big"))


def draw():
    # Colors 17 to 20 are colors 1 to 4 of the sprites, and color 17 is also for text.
    m.palette(17, b"\xff\xd0\x20\xff\xf8\xa0\x80\x48\x18\xc8\x88\x40")
    for i in range(8):  # the sky, from black to purple
        m.palette(224 + i, bytes((i * 10, i * 3, 24 + i * 12)))
        m.rect(0, i * 27, 320, 27, 224 + i, True)
    m.rect(0, FLOOR, 320, 24, 0x08, True)
    m.rect(0, FLOOR, 320, 2, 0x10, True)
    m.text(9, 12, "Catch the falling stars", 1)
    for i in range(40):
        m.pixel(rand(320), rand(150), 255 if i & 1 else 146)
    load_sprite(STAR_AT, STAR, 16)
    load_sprite(BASKET_AT, BASKET, 32)


def wait_start():
    m.pressed()  # forget the buttons pressed before
    while not m.pressed() & m.START:
        m.wait_frame()
        rand(1)  # so the stars depend on when START is pressed


def play():
    score = 0
    lives = 3
    speed = 2
    noise = 0  # how long the sound of a miss has left
    x = 144
    xs = [0] * COUNT
    ys = [-16 - i * 70 for i in range(COUNT)]
    for i in range(COUNT):
        xs[i] = i * LANE + rand(LANE)
        m.sprite(i + 1, xs[i], ys[i], STAR_AT, 16, 16, 4, 1)
    m.sprite(0, x, FLOOR - 16, BASKET_AT, 32, 16, 4, 1)
    m.text(1, 1, "Score 0", 1)
    m.text(32, 1, "Lives 3", 1)

    # What is done every time is kept short. Each step in Python takes a fraction of a
    # millisecond, and the fewer there are, the smoother the game is. Local variables are
    # quicker than globals and attributes.
    wait, joy, move = m.wait_frame, m.joy, m.sprite_move
    left, right = m.LEFT, m.RIGHT
    while lives:
        wait()
        buttons = joy()
        if buttons & left:
            x = max(x - 10, 0)
        elif buttons & right:
            x = min(x + 10, 288)
        move(0, x, FLOOR - 16)  # even if it's still, so that the speed stays the same
        if noise:
            noise -= 1
            if not noise:
                m.psg(0)
        i = 0
        for y in ys:
            y += speed
            if y > FLOOR - 32:  # low enough to be caught
                # collision() says that the basket touches a star, but not which one.
                if -16 < xs[i] - x < 32 and m.collision():
                    m.fm(score & 7, TUNE[score & 7])
                    score += 1
                    speed = 2 + score // 10
                    m.text(7, 1, str(score), 1)
                    y = -16
                elif y >= FLOOR - 12:
                    lives -= 1
                    m.text(38, 1, str(lives), 1)
                    m.psg(0, 400, 48, m.NOISE)
                    noise = 4
                    y = -16
                if y < 0:  # back to the top, somewhere else
                    xs[i] = i * LANE + rand(LANE)
            ys[i] = y
            i += 1
            move(i, xs[i - 1], y)
    wait(15)  # let the last sound be heard
    m.psg(0)


def main():
    try:
        m.reset()  # 320x240, if it was 640x480
        m.cls()
        draw()
        while True:
            m.text(14, 15, "Press START")
            wait_start()
            m.cls()
            play()
            m.text(15, 12, "Game over", 1)
    finally:
        m.reset()  # clear the graphics and the sound
        m.cls()


main()
