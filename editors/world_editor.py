import pygame as pg
import math
import json
import copy

pg.init()
screen = pg.display.set_mode((800, 600))
clock = pg.time.Clock()
font = pg.font.SysFont("Arial",16)
bigfont = pg.font.SysFont("Arial",20)

working = True
pos = [0, 0]
scale = 2
sW, sH = screen.get_size()

textures = pg.image.load("sprites.png").convert_alpha()
flats = pg.image.load("flats.png").convert_alpha()

flatW, flatH = [int(i//32) for i in flats.get_size()]
texW, texH = [int(i) for i in textures.get_size()]

sel_linedef = -1
tex_linedef = ""
edit_choice = -1
mode = "lines"
creating_line = 0
worldW = 512
worldH = 512
tilesize = 32

curfloor = [0,  0,  0]
curceil = [64,  0,  0]
cursig = [0, -1, 0, [0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]]

def translate(base, player):
    return [sW/2 + ( base[1] - player[1])*scale,
            sH/2 + (-base[0] + player[0])*scale] 

def detranslate(coord, player):
    return [-(coord[1] - sH/2)/scale + player[0],
             (coord[0] - sW/2)/scale + player[1],]

def line_distance(p0, p1, p2):
    x0, y0 = p0
    x1, y1 = p1
    x2, y2 = p2
    return abs((y2-y1)*x0 - (x2-x1)*y0 + x2*y1 - y2*x1)/((y2 - y1)**2 + (x2 - x1)**2)**0.5

readfile = None
with open("world.json", encoding="utf-8") as f:
    readfile = json.loads(f.read())

lines = readfile["lines"]
floors = readfile["floor"]
ceilings = readfile["ceil"]
filetracks = readfile["tracks"]
signal_stuff = readfile["signals"]
tracks = {0:"not_a_track"}
routes = readfile["routes"]

global_moveX = 0
global_moveY = 0

for track in filetracks:
    tracks[int(track)] = filetracks[track]
    tracks[int(track)][0][0] += 32*global_moveX
    tracks[int(track)][1][0] += 32*global_moveX
    tracks[int(track)][0][1] += 32*global_moveY
    tracks[int(track)][1][1] += 32*global_moveY
    #if tracks[int(track)][0][0] >= 50*32: tracks[int(track)][0][0] += 32*12
    #if tracks[int(track)][1][0] >= 50*32: tracks[int(track)][1][0] += 32*12

tracks[0] = "not_a_track"

if tracks != {}: mintrack = max(list(tracks.keys()))
mintrack += 1
print("mt:", mintrack)

copied = [0, 0, [0, 0, 0, 0], True]

for i, line in enumerate(lines):
    lines[i][0][0] += 32*global_moveX
    lines[i][1][0] += 32*global_moveX
    lines[i][0][1] += 32*global_moveY
    lines[i][1][1] += 32*global_moveY
    #if lines[i][0][0] >= 50*32: lines[i][0][0] += 32*12 #135
    #if lines[i][1][0] >= 50*32: lines[i][1][0] += 32*12
    if line[3] == 0: print(i)


new_floor = {}
for i in floors:
    x, y = map(int, i.split(":"))
    if 0 <= x+global_moveX <= worldW and 0 <= x+global_moveY <= worldH:
        new_floor[f"{x+global_moveX}:{y+global_moveY}"] = floors[i]
        
new_ceil = {}
for i in ceilings:
    x, y = map(int, i.split(":"))
    if 0 <= x+global_moveX <= worldW and 0 <= x+global_moveY <= worldH:
        new_ceil[f"{x+global_moveX}:{y+global_moveY}"] = ceilings[i]

        
new_signal = {}
for i in signal_stuff:
    x, y = map(int, i.split(":"))
    if 0 <= x+global_moveX <= worldW and 0 <= x+global_moveY <= worldH:
        new_signal[f"{x+global_moveX}:{y+global_moveY}"] = signal_stuff[i]

floors = new_floor
ceilings = new_ceil
signal_stuff = new_signal

#for i in range(3):
#    for j in range(4):
#        lines[-i*4-j-1][0][0] += 32*2*(i+1)
#        lines[-i*4-j-1][1][0] += 32*2*(i+1)

#for i in range(len(floors)):
#    floors[i] = [[0, 0, 0]]*4+floors[i][:-4]
#    ceilings[i] = [[64, 0, 0]]*4+ceilings[i][:-4]
#floors = floors[:50] + [[[0,0,0]]*512]*12 + floors[50:]
#ceilings = ceilings[:50] + [[[64,0,0]]*512]*12 + ceilings[50:]

old_m_pos = (0,0)


while working:
    if sel_linedef == -1 and mode == "lines": edit_choice = -1
    if mode in ["floors", "ceilings"] : sel_linedef = -1
    uni = ""
    scroll = 0

    for evt in pg.event.get():
        if evt.type == pg.QUIT:
            working = False

        elif evt.type == pg.KEYDOWN:
            uni += evt.unicode
            
        elif evt.type == pg.MOUSEBUTTONDOWN:
            if evt.button == 4: scroll =  1
            if evt.button == 5: scroll = -1

    screen.fill("black")

    for i in range(-10, 10):
        pg.draw.line(screen, "gray", (0, sH/2 + (tilesize*i+pos[0]%tilesize)*scale), (sW, sH/2 + (tilesize*i+pos[0]%tilesize)*scale))
        
    for i in range(-20, 20):
        pg.draw.line(screen, "gray", (sW/2 + (tilesize*i-pos[1]%tilesize)*scale, 0), (sW/2 + (tilesize*i-pos[1]%tilesize)*scale, sH))

    pX = pos[0]//tilesize
    pY = pos[1]//tilesize
    
    m_pos = pg.mouse.get_pos()
    m_btn = pg.mouse.get_just_pressed()
    keys = pg.key.get_pressed()
    keydowns = pg.key.get_just_pressed()

    for i in range(-10, 10):
        for j in range(-20, 20):
            bX = int(pX + i)
            bY = int(pY + j)
            curdict = floors if mode != "ceilings" else ceilings
            if f"{bX}:{bY}" in curdict:
                h, texX, texY = curdict[f"{bX}:{bY}"]
                if texX > 0 or texY > 0:
                    tex = pg.transform.rotate(flats.subsurface(32*texX,32*texY,32,32),90)
                    screen.blit(pg.transform.scale_by(tex, scale), (
                        (sW/2 + ( tilesize*j-pos[1]%tilesize)*scale, 
                         sH/2 + (-tilesize*i+pos[0]%tilesize-tilesize)*scale)
                        ))
                    if keys[pg.K_h] and mode in ["ceilings", "floors"]:
                        t = bigfont.render(str(h), True, "white", "black")
                        screen.blit(t, (
                            (sW/2 + ( tilesize*j-pos[1]%tilesize)*scale + 32 - t.get_width()/2, 
                             sH/2 + (-tilesize*i+pos[0]%tilesize-tilesize)*scale + 32 - t.get_height()/2)
                            ))

            if mode == "signals":
                if f"{bX}:{bY}" in signal_stuff:
                    sig = signal_stuff[f"{bX}:{bY}"]
                    if sig[1] == 0: tex = pg.transform.rotate(flats.subsurface(32*15,0,32,32),-90*sig[2])
                    elif sig[1] == 1: tex = pg.transform.rotate(flats.subsurface(32*14,0,32,32),-90*sig[2])
                    elif sig[1] == 2: tex = pg.transform.rotate(flats.subsurface(32*13,0,32,32),-90*sig[2])

                    elif sig[1] ==-1: tex = pg.transform.rotate(flats.subsurface(32*15,32,32,32),-90*sig[2])
                    elif sig[1] ==-2: tex = pg.transform.rotate(flats.subsurface(32*14,32,32,32),-90*sig[2])
                    else: tex = pg.transform.rotate(flats.subsurface(32*12,0,32,32), 0)

                    if sig[1] ==-2 and sig[0]==1: tex = pg.transform.rotate(flats.subsurface(32*13,32,32,32),-90*sig[2])

                    screen.blit(pg.transform.scale_by(tex, scale), (
                        (sW/2 + ( tilesize*j-pos[1]%tilesize)*scale, 
                         sH/2 + (-tilesize*i+pos[0]%tilesize-tilesize)*scale)
                        ))
                    if keys[pg.K_h]:
                        t = bigfont.render(str(sig[0]), True, "white", "black")
                        screen.blit(t, (
                            (sW/2 + ( tilesize*j-pos[1]%tilesize)*scale + 32 - t.get_width()/2, 
                             sH/2 + (-tilesize*i+pos[0]%tilesize-tilesize)*scale + 32 - t.get_height()/2)
                            ))
            

    chose_ld = False

    for i in range(len(lines)):
        line = lines[i]

        a = translate(line[0], pos)
        b = translate(line[1], pos)

        pg.draw.line(screen, "yellow" if sel_linedef == i and mode == "lines" else "white", a, b, 2)
        t = bigfont.render(str(i), True, "white", "black")
        if mode == "lines" and sel_linedef == i:
            dx = line[1][0] - line[0][0]
            dy = line[1][1] - line[0][1]
            dl = (dx**2 + dy**2)**0.5+1
            dx/=dl
            dy/=dl
            c = translate([(line[1][0] + line[0][0])/2, (line[1][1] + line[0][1])/2], pos)
            d = translate([(line[1][0] + line[0][0])/2+dy*4*scale, (line[1][1] + line[0][1])/2-dx*4*scale], pos)

            pg.draw.line(screen, "yellow", c, d, 2)
        elif mode == "lines": screen.blit(t, ((a[0]+b[0])/2-t.get_width()/2, (a[1]+b[1])/2-t.get_height()/2))

        if creating_line == 0 and m_btn[0] and (sel_linedef == -1 or m_pos[0] < sW-200) and mode == "lines":
            dist = line_distance(m_pos, a, b)
            if dist < 12 and (
                min(a[0], b[0]) - 8 <= m_pos[0] and
                max(a[0], b[0]) + 8 >= m_pos[0] and
                min(a[1], b[1]) - 8 <= m_pos[1] and
                max(a[1], b[1]) + 8 >= m_pos[1]
            ):
                sel_linedef = i
                chose_ld = True

    if mode in ["tracks", "signals"]:
        for i in tracks:
            if i != 0:
                line = tracks[i]

                a = translate(line[0], pos)
                b = translate(line[1], pos)

                color = "yellow" if sel_linedef == i and mode == "tracks" else ("red" if line[2][0] == 0 or line[3][0] == 0 else "white")
                color = (192, 192, 192) if mode == "signals" else color

                pg.draw.line(screen, color, a, b, 2)

                if mode == "tracks":
                    t = bigfont.render(str(i), True, "white", "black")
                    if sel_linedef != i: screen.blit(t, ((a[0]+b[0])/2-t.get_width()/2, (a[1]+b[1])/2-t.get_height()/2))
                    else:
                        pg.draw.circle(screen, "red"  , a, 4)
                        pg.draw.circle(screen, "green", b, 4)

                if creating_line == 0 and m_btn[0] and (sel_linedef == -1 or m_pos[0] < sW-200) and mode == "tracks":
                    dist = line_distance(m_pos, a, b)
                    if dist < 12 and (
                        min(a[0], b[0]) - 8 <= m_pos[0] and
                        max(a[0], b[0]) + 8 >= m_pos[0] and
                        min(a[1], b[1]) - 8 <= m_pos[1] and
                        max(a[1], b[1]) + 8 >= m_pos[1]
                    ):
                        sel_linedef = i
                        chose_ld = True

    if m_btn[0] and creating_line == 0 and not chose_ld and m_pos[0] < sW-200 and mode == "lines" :
        sel_linedef = -1
    if m_btn[0] and creating_line == 0 and not chose_ld and m_pos[0] < sW-150 and mode == "tracks":
        sel_linedef = -1

    if (m_btn[0] or m_btn[2]) and m_pos[0] < sW-150 and mode == "floors":
        bX, bY = [int(i//tilesize) for i in detranslate(m_pos, pos)]

        if 0 <= bX < worldW and 0 <= bY < worldH:
            if m_btn[0]: floors[f"{bX}:{bY}"] = [curfloor[0], curfloor[1], curfloor[2]]
            if m_btn[2] and f"{bX}:{bY}" in floors: floors.pop(f"{bX}:{bY}")

    if (m_btn[0] or m_btn[2]) and m_pos[0] < sW-150 and mode == "ceilings":
        bX, bY = [int(i//tilesize) for i in detranslate(m_pos, pos)]

        if 0 <= bX < worldW and 0 <= bY < worldH:
            if m_btn[0]: ceilings[f"{bX}:{bY}"] = [curceil[0], curceil[1], curceil[2]]
            if m_btn[2] and f"{bX}:{bY}" in ceilings: ceilings.pop(f"{bX}:{bY}")

            
    if (m_btn[0] or m_btn[1] or m_btn[2]) and m_pos[0] < sW-200 and mode == "signals":
        bX, bY = [int(i//tilesize) for i in detranslate(m_pos, pos)]

        if 0 <= bX < worldW and 0 <= bY < worldH:
            if m_btn[0]: signal_stuff[f"{bX}:{bY}"] = copy.deepcopy(cursig)
            if m_btn[1] and f"{bX}:{bY}" in signal_stuff: cursig = copy.deepcopy(signal_stuff[f"{bX}:{bY}"])
            if m_btn[2] and f"{bX}:{bY}" in signal_stuff: signal_stuff.pop(f"{bX}:{bY}")

    tex_linedef = "" if sel_linedef == -1 else str(sel_linedef)

    pg.draw.circle(screen, "red", translate((0,0), pos), 2)

    if pg.mouse.get_pressed()[1]:
        pos[1] += int((old_m_pos[0] - m_pos[0])/scale)
        pos[0] -= int((old_m_pos[1] - m_pos[1])/scale)

    sp = 32 if keys[pg.K_LSHIFT] else 4
    if keys[pg.K_UP   ] and -1 == edit_choice: pos[0] += sp
    if keys[pg.K_DOWN ] and -1 == edit_choice: pos[0] -= sp
    if keys[pg.K_LEFT ] and -1 == edit_choice: pos[1] -= sp
    if keys[pg.K_RIGHT] and -1 == edit_choice: pos[1] += sp

    if keys[pg.K_LALT]:
        t = font.render(str(detranslate(m_pos, pos)), True, "white", "black")
        screen.blit(t, (m_pos[0], m_pos[1]+t.get_height()*0.5))
        t = font.render(str([int(i/tilesize) for i in detranslate(m_pos, pos)]), True, "white", "black")
        screen.blit(t, (m_pos[0], m_pos[1]+t.get_height()*1.5))

    if keydowns[pg.K_MINUS ] and edit_choice == -1: scale /= 2
    if keydowns[pg.K_EQUALS] and edit_choice == -1: scale *= 2

    if sel_linedef != -1 and mode == "lines" and creating_line == 0:
        pg.draw.rect(screen, "gray", (sW-200, 0, 200, sH))

        names = ["x1:", "y1:", "x2:", "y2:", "z:", "h:", "tX:", "tY:", "tW:", "tH:", "texOff", "tile:", "trans:", "2side:", "sig:"]
        line = lines[sel_linedef]

        for i, e in enumerate(line[0]+line[1]+line[2:4]+line[4]+line[5:]):
            if i == edit_choice:
                if 0 <= edit_choice <= 3:
                    sp = 1 if not keys[pg.K_LSHIFT] else int(tilesize/2)

                    if keys[pg.K_LSHIFT]:
                        lines[sel_linedef][int(edit_choice/2)][0] = round(lines[sel_linedef][int(edit_choice/2)][0]/(tilesize/2))*(tilesize/2)
                        lines[sel_linedef][int(edit_choice/2)][1] = round(lines[sel_linedef][int(edit_choice/2)][1]/(tilesize/2))*(tilesize/2)
                    
                    if keydowns[pg.K_UP   ]: lines[sel_linedef][int(edit_choice/2)][0] += sp
                    if keydowns[pg.K_DOWN ]: lines[sel_linedef][int(edit_choice/2)][0] -= sp
                    if keydowns[pg.K_LEFT ]: lines[sel_linedef][int(edit_choice/2)][1] -= sp
                    if keydowns[pg.K_RIGHT]: lines[sel_linedef][int(edit_choice/2)][1] += sp

                    if line[int(edit_choice/2)][0] < 0: lines[sel_linedef][int(edit_choice/2)][0] = 0
                    if line[int(edit_choice/2)][1] < 0: lines[sel_linedef][int(edit_choice/2)][1] = 0

                    for char in uni:
                        if char in "0123456789":
                            lines[sel_linedef][int(edit_choice/2)][i%2] *= 10
                            lines[sel_linedef][int(edit_choice/2)][i%2] += int(char)
                            
                    if keydowns[pg.K_BACKSPACE]:
                        lines[sel_linedef][int(edit_choice/2)][i%2] = int(lines[sel_linedef][int(edit_choice/2)][i%2] / 10)
                elif i == 4:

                    for char in uni:
                        if char in "0123456789":
                            lines[sel_linedef][2] *= 10
                            lines[sel_linedef][2] += int(char)
                        if char == "-" or char == "_": lines[sel_linedef][2] *= -1
                            
                    if keydowns[pg.K_BACKSPACE]: lines[sel_linedef][2] = int(lines[sel_linedef][2] / 10)
                elif i == 5:

                    for char in uni:
                        if char in "0123456789":
                            lines[sel_linedef][3] *= 10
                            lines[sel_linedef][3] += int(char)
                            
                    if keydowns[pg.K_BACKSPACE]: lines[sel_linedef][3] = int(lines[sel_linedef][3] / 10)
                elif i == 10:

                    for char in uni:
                        if char in "0123456789":
                            lines[sel_linedef][5] *= 10
                            lines[sel_linedef][5] += int(char)
                            
                    if keydowns[pg.K_BACKSPACE]: lines[sel_linedef][5] = int(lines[sel_linedef][5] / 10)

                elif (i < 13):
                    for char in uni:
                        if char in "0123456789":
                            lines[sel_linedef][4][i-6] *= 10
                            lines[sel_linedef][4][i-6] += int(char)
                            
                    if keydowns[pg.K_BACKSPACE]: lines[sel_linedef][4][i-6] = int(lines[sel_linedef][4][i-6] / 10)

                    if lines[sel_linedef][4][0] + lines[sel_linedef][4][2] >= texW:
                        if i == 6: lines[sel_linedef][4][0] = texW - lines[sel_linedef][4][2]
                        if i == 8: lines[sel_linedef][4][2] = texW - lines[sel_linedef][4][0]
                        
                    if lines[sel_linedef][4][1] + lines[sel_linedef][4][3] >= texH:
                        if i == 7: lines[sel_linedef][4][1] = texH - lines[sel_linedef][4][3]
                        if i == 9: lines[sel_linedef][4][3] = texH - lines[sel_linedef][4][1]
                else:
                    for char in uni:
                        if char in "0123456789":
                            lines[sel_linedef][i-5] *= 10
                            lines[sel_linedef][i-5] += int(char)
                            
                    if keydowns[pg.K_BACKSPACE]: lines[sel_linedef][i-5] = int(lines[sel_linedef][i-5] / 10)

                


            screen.blit(bigfont.render(names[i], True, "black"), (sW-200+10, 10+30*i))
            t = bigfont.render(" "+str(e)+" ", True, "white" if edit_choice != i else "black", "black" if edit_choice != i else "white")
            r = pg.draw.rect(screen, "black" if edit_choice != i else "white",(sW-200+40, 10+30*i,150,bigfont.get_height()))
            screen.blit(t, (sW-200+190-t.get_width(), 10+30*i))
            if 0 <= m_pos[0]-r[0] <= r[2] and 0 <= m_pos[1]-r[1] <= r[3] and m_btn[0]:
                if   i == 11: lines[sel_linedef][6] = not lines[sel_linedef][6]
                elif i == 12: lines[sel_linedef][7] = not lines[sel_linedef][7]
                elif i == 13: lines[sel_linedef][8] = not lines[sel_linedef][8]
                else: edit_choice = i if edit_choice != i else -1

        try:
            tex = pg.transform.scale_by(textures.subsurface(line[4]).convert_alpha(), 2)
            screen.blit(tex, (sW/2 - tex.get_width()/2, sH-tex.get_height()-10))
        except: pass
    
    if mode == "floors":
        pg.draw.rect(screen, "gray", (sW-150, 0, 150, sH))
        names = ["h:", "texX:", "texY:"]

        for i, e in enumerate(curfloor):
            if i == edit_choice:
                if i == 0:
                    for char in uni:
                        if char in "0123456789":
                            curfloor[0] *= 10
                            curfloor[0] += int(char)
                        if char == "-" or char == "_": curfloor[0] *= -1
                    if keydowns[pg.K_BACKSPACE]: curfloor[0] = int(curfloor[0] / 10)
                if i in [1, 2]:
                    for char in uni:
                        if char in "0123456789":
                            curfloor[i] *= 10
                            curfloor[i] += int(char)

                        if curfloor[i] > [0, flatW, flatH][i]: curfloor[i] = [0, flatW, flatH][i]-1
                    if keydowns[pg.K_BACKSPACE]: curfloor[i] = int(curfloor[i] / 10)

            screen.blit(bigfont.render(names[i], True, "black"), (sW-150+10, 10+30*i))
            t = bigfont.render(" "+str(e)+" ", True, "white" if edit_choice != i else "black", "black" if edit_choice != i else "white")
            r = pg.draw.rect(screen, "black" if edit_choice != i else "white",(sW-150+50, 10+30*i,90,bigfont.get_height()))
            screen.blit(t, (sW-150+140-t.get_width(), 10+30*i))
            if 0 <= m_pos[0]-r[0] <= r[2] and 0 <= m_pos[1]-r[1] <= r[3]:
                if m_btn[0]:
                    edit_choice = i if edit_choice != i else -1
                if scroll != 0 and i > 0:
                    curfloor[i] += scroll
                    if curfloor[i] > [0, flatW, flatH][i]: curfloor[i] = [0, flatW, flatH][i]-1
                    if curfloor[i] < 0: curfloor[i] = 0
    if mode == "ceilings":
        pg.draw.rect(screen, "gray", (sW-150, 0, 150, sH))
        names = ["h:", "texX:", "texY:"]

        for i, e in enumerate(curceil):
            if i == edit_choice:
                if i == 0:
                    for char in uni:
                        if char in "0123456789":
                            curceil[0] *= 10
                            curceil[0] += int(char)
                        if char == "-" or char == "_": curceil[0] *= -1
                    if keydowns[pg.K_BACKSPACE]: curceil[0] = int(curceil[0] / 10)
                if i in [1, 2]:
                    for char in uni:
                        if char in "0123456789":
                            curceil[i] *= 10
                            curceil[i] += int(char)

                        if curceil[i] > [0, flatW, flatH][i]: curceil[i] = [0, flatW, flatH][i]-1
                    if keydowns[pg.K_BACKSPACE]: curceil[i] = int(curceil[i] / 10)

            screen.blit(bigfont.render(names[i], True, "black"), (sW-150+10, 10+30*i))
            t = bigfont.render(" "+str(e)+" ", True, "white" if edit_choice != i else "black", "black" if edit_choice != i else "white")
            r = pg.draw.rect(screen, "black" if edit_choice != i else "white",(sW-150+50, 10+30*i,90,bigfont.get_height()))
            screen.blit(t, (sW-150+140-t.get_width(), 10+30*i))
            if 0 <= m_pos[0]-r[0] <= r[2] and 0 <= m_pos[1]-r[1] <= r[3]:
                if m_btn[0]:
                    edit_choice = i if edit_choice != i else -1
                if scroll != 0 and i > 0:
                    curfloor[i] += scroll
                    if curfloor[i] > [0, flatW, flatH][i]: curfloor[i] = [0, flatW, flatH][i]-1
                    if curfloor[i] < 0: curfloor[i] = 0

    if sel_linedef != -1 and mode == "tracks" and creating_line == 0:
        pg.draw.rect(screen, "gray", (sW-150, 0, 200, sH))

        names = ["AN:", "AD:", "BN:", "BD:", "stop:"]
        line = tracks[sel_linedef]

        for i, e in enumerate(line[2]+line[3]+line[4:]):
            if i == edit_choice:
                for char in uni:
                    if char in "0123456789":
                        tracks[sel_linedef][2+int(i/2)][i%2] *= 10
                        tracks[sel_linedef][2+int(i/2)][i%2]+= int(char)
                        
                if keydowns[pg.K_BACKSPACE]:
                    tracks[sel_linedef][2+int(i/2)][i%2]= int(tracks[sel_linedef][2+int(i/2)][i%2] / 10)

            if i != edit_choice and i != 0 and i < 4 and tracks[sel_linedef][2+int(i/2)][i%2] not in tracks.keys():
                tracks[sel_linedef][2+int(i/2)][i%2] = 0

            screen.blit(bigfont.render(names[i], True, "black"), (sW-150+10, 10+30*i))
            t = bigfont.render(" "+str(e)+" ", True, "white" if edit_choice != i else "black", "black" if edit_choice != i else "white")
            r = pg.draw.rect(screen, "black" if edit_choice != i else "white",(sW-150+50, 10+30*i,90,bigfont.get_height()))
            screen.blit(t, (sW-150+140-t.get_width(), 10+30*i))
            if 0 <= m_pos[0]-r[0] <= r[2] and 0 <= m_pos[1]-r[1] <= r[3] and m_btn[0]:
                if i == 4: tracks[sel_linedef][4] = not tracks[sel_linedef][4] 
                else: edit_choice = i if edit_choice != i else -1

    if mode == "signals":
        pg.draw.rect(screen, "gray", (sW-200, 0, 200, sH))
        names = ["id:", "type:", "spin:", "1:", "2:", "3:", "4:"]

        for i, e in enumerate(cursig):
            if i <= 2:
                if i == edit_choice:
                    if i <= 1:
                        for char in uni:
                            if char in "0123456789":
                                cursig[i] *= 10
                                cursig[i] += int(char)
                            if (char == "-" or char == "_") and i == 1: cursig[1] *= -1

                        if keydowns[pg.K_BACKSPACE]: cursig[i] = int(cursig[i] / 10)

                screen.blit(bigfont.render(names[i], True, "black"), (sW-200+10, 10+30*i))
                t = bigfont.render(" "+str(e)+" ", True, "white" if edit_choice != i else "black", "black" if edit_choice != i else "white")
                r = pg.draw.rect(screen, "black" if edit_choice != i else "white",(sW-200+50, 10+30*i,140,bigfont.get_height()))
                screen.blit(t, (sW-200+190-t.get_width(), 10+30*i))
                if 0 <= m_pos[0]-r[0] <= r[2] and 0 <= m_pos[1]-r[1] <= r[3]:
                    if m_btn[0]:
                        if i == 2: cursig[2] = (cursig[2]+1)%4
                        else: edit_choice = i if edit_choice != i else -1
            else:
                screen.blit(bigfont.render(names[i], True, "black"), (sW-200+10, 10+30*i))
                for j in range(4):
                    ii =  3+(i-3)*4+j

                    if ii == edit_choice:
                        
                        for char in uni:
                            if char in "0123456789":
                                cursig[i][j] *= 10
                                cursig[i][j] += int(char)

                        if keydowns[pg.K_BACKSPACE]: cursig[i][j] = int(cursig[i][j] / 10)

                    t = bigfont.render(" "+str(e[j])+" ", True, "white" if edit_choice != ii else "black", "black" if edit_choice != ii else "white")
                    r = pg.draw.rect(screen, "black" if edit_choice != ii else "white",(sW-200+30+40*j, 10+30*i,35,bigfont.get_height()))
                    screen.blit(t, (sW-200+30+35+40*j-t.get_width(), 10+30*i))
                    if 0 <= m_pos[0]-r[0] <= r[2] and 0 <= m_pos[1]-r[1] <= r[3]:
                        if m_btn[0]:
                            edit_choice = ii if edit_choice != ii else -1

    ## second keyboard block

    if keydowns[pg.K_f] and mode == "lines" and 0 <= sel_linedef < len(lines):
        a, b = lines[sel_linedef][1], lines[sel_linedef][0] 
        lines[sel_linedef][0], lines[sel_linedef][1] = a, b

    if keydowns[pg.K_n] and mode == "lines" and creating_line == 0:
        sel_linedef = len(lines)
        creating_line = 1
        lines.append([[0,0], [0,0], 0, 0, [0, 0, 0, 0], 0, True, False, False, 0])
        
    if keydowns[pg.K_n] and mode == "tracks" and creating_line == 0:
        sel_linedef = mintrack
        creating_line = 1
        tracks[mintrack] = [[0,0], [0,0], [0,0], [0,0], False]

    if keydowns[pg.K_DELETE] and sel_linedef != -1 and creating_line == 0 and mode == "lines":
        lines.pop(sel_linedef)
        sel_linedef = -1

    if keydowns[pg.K_DELETE] and sel_linedef != -1 and creating_line == 0 and mode == "tracks":
        for l in tracks:
            if l != 0:
                for i, j in [[2, 0], [2, 1], [3, 0], [3, 1]]:
                    if tracks[l][i][j]==sel_linedef:
                        print(l)
                        tracks[l][i][j]=0
                        break
        tracks.pop(sel_linedef)
        sel_linedef = -1

    if keys[pg.K_LCTRL] and keydowns[pg.K_c]:
        copied = [0, 0, [0, 0, 0, 0], True, False, False]
        if sel_linedef != -1:
            copied = copy.deepcopy(lines[sel_linedef][2:])

    if keys[pg.K_LCTRL] and keydowns[pg.K_v] and sel_linedef != -1:
        lines[sel_linedef][2] = copied[0]
        lines[sel_linedef][3] = copied[1]
        lines[sel_linedef][4] = copied[2]
        lines[sel_linedef][5] = copied[3]
        lines[sel_linedef][6] = copied[4]
        lines[sel_linedef][7] = copied[5]
        lines[sel_linedef][8] = copied[6]
        lines[sel_linedef][9] = copied[7]

    if keydowns[pg.K_ESCAPE]:
        if creating_line > 0:
            creating_line = 0
            if mode == "lines":
                lines = lines[:-1]
            if mode == "tracks":
                tracks.pop(sel_linedef)
        if edit_choice == -1: sel_linedef = -1
        else: edit_choice = -1

    if keydowns[pg.K_RETURN]: edit_choice = -1

    if creating_line > 0 and mode == "lines":
        wp = detranslate(m_pos, pos)
        lines[sel_linedef][creating_line-1] = wp
        
        if m_btn[0]:
            creating_line += 1

        if creating_line == 3: creating_line = 0
        
    if creating_line > 0 and mode == "tracks":
        wp = detranslate(m_pos, pos)
        halftile = (tilesize/2)
        simple_wp = (round((wp[0])/halftile), round((wp[1])/halftile))
        wp = (round((wp[0])/halftile)*halftile, round((wp[1])/halftile)*halftile)
        if keys[pg.K_LSHIFT] and len(tracks) > 2 and tracks[list(tracks.keys())[-2]][3][0] == 0:
            tracks[sel_linedef][0] = tracks[list(tracks.keys())[-2]][1]
            tracks[sel_linedef][1] = wp

        else:
            tracks[sel_linedef][creating_line-1] = wp

        if m_btn[0] and keys[pg.K_LSHIFT] and len(tracks) > 2 and sum(simple_wp)%2==1 and tracks[list(tracks.keys())[-2]][3][0] == 0:
            tracks[sel_linedef][2][0] = list(tracks.keys())[-2]
            tracks[list(tracks.keys())[-2]][3][0] = sel_linedef
            creating_line = 3
        
        if creating_line < 3 and m_btn[0] and sum(simple_wp)%2==1 and tracks[sel_linedef][0] != tracks[sel_linedef][1]:
            creating_line += 1

        if creating_line == 3:
            creating_line = 0

            mintrack += 1

    if keydowns[pg.K_TAB] and creating_line == 0:
        edit_choice = -1
        mode = {"lines":"floors", "floors": "ceilings", "ceilings": "tracks", "tracks":"signals", "signals": "lines"}[mode]

    screen.blit(bigfont.render(f"Mode: {mode}", True, "white", "black"), (10, 10))

    old_m_pos = m_pos
    pg.display.flip()
    clock.tick(60)

tracks = dict(sorted(tracks.items()))
simpled_tracks = {}
track_keys = list(tracks.keys())
for e, i in enumerate(tracks):
    if i == 0: continue

    simpled_tracks[e] = [
        tracks[i][0],
        tracks[i][1],
        [track_keys.index(tracks[i][2][0]), track_keys.index(tracks[i][2][1])],
        [track_keys.index(tracks[i][3][0]), track_keys.index(tracks[i][3][1])],
        tracks[i][4],
    ]

with open("world.json", "w", encoding="utf-8") as f:
    f.write(json.dumps({"lines":lines, "floor": floors, "ceil": ceilings, "tracks": simpled_tracks, "signals":signal_stuff, "routes": routes}))

for sigpos in signal_stuff:
    signal = signal_stuff[sigpos]
    bX, bY = map(int, sigpos.split(":"))

    if signal[1] >= -1:
        ang = math.radians(180+90*signal[2])
        rsin, rcos = math.sin(ang), math.cos(ang)
        lines.append([
            [(bX+0.5)*tilesize-rsin*12.1+rcos*2, (bY+0.5)*tilesize-rcos*12.1+rsin*2],
            [(bX+0.5)*tilesize-rsin*15.9+rcos*2, (bY+0.5)*tilesize-rcos*15.9+rsin*2],
            0, 16,
            [144, 148, 8, 16], 0,
            False, True, True,
            signal[0]
        ])
        lines.append([
            [(bX+0.5)*tilesize-rsin*15.9-rcos*2, (bY+0.5)*tilesize-rcos*15.9-rsin*2],
            [(bX+0.5)*tilesize-rsin*12.1-rcos*2, (bY+0.5)*tilesize-rcos*12.1-rsin*2],
            0, 16, [136, 148, 8, 16], 0, False, True, True, 0
        ])
        lines.append([
            [(bX+0.5)*tilesize-rsin*15.9-rcos*2, (bY+0.5)*tilesize-rcos*15.9-rsin*2],
            [(bX+0.5)*tilesize-rsin*15.9+rcos*2, (bY+0.5)*tilesize-rcos*15.9+rsin*2],
            0, 16, [136, 148, 8, 16], 0, False, True, True, 0
        ])
        lines.append([
            [(bX+0.5)*tilesize-rsin*12.1+rcos*2, (bY+0.5)*tilesize-rcos*12.1+rsin*2],
            [(bX+0.5)*tilesize-rsin*12.1-rcos*2, (bY+0.5)*tilesize-rcos*12.1-rsin*2],
            0, 16, [136, 148, 8, 16], 0, False, True, True, 0
        ])

    
with open("world.amf", "w", encoding="utf-8") as f:
    f.write("[amf_header]\n")
    scale = 1
    for line in lines:
        if (len(line) < 10): print(line)
        f.write("[line]\n")
        f.write(f"{line[0][0]*scale} {line[0][1]*scale}\n")
        f.write(f"{line[1][0]*scale} {line[1][1]*scale}\n")
        f.write(f"{int(line[2]*scale)} {int(line[3]*scale)}\n")
        f.write(f"{line[4][0]} {line[4][1]} {line[4][2]} {line[4][3]}\n")
        f.write(f"{int(line[5])} {int(line[6])}  {int(line[7])}  {int(line[8])}\n")
        f.write(f"{int(line[9])}\n")

    for track_id in simpled_tracks:
        line = simpled_tracks[track_id]
        f.write("[track]\n")
        f.write(f"{line[0][0]*scale} {line[0][1]*scale}\n")
        f.write(f"{line[1][0]*scale} {line[1][1]*scale}\n")
        f.write(f"{line[2][0]} {line[2][1]}\n")
        f.write(f"{line[3][0]} {line[3][1]}\n")
        f.write(f"{int(line[4])}\n")
        
    f.write("[tiles]\n")
    for i in range(worldW):
        for j in range(worldH):
            fh, fx, fy, ch, cx, cy = 0, 0, 0, 0, 0, 0

            if f"{i}:{j}" in floors:
                fh, fx, fy = floors[f"{i}:{j}"]
            if f"{i}:{j}" in ceilings:
                ch, cx, cy = ceilings[f"{i}:{j}"]
            if fx+fy+cx+cy > 0:
                f.write(f"{i} {j} {fh} {fx} {fy} {ch} {cx} {cy}\n")
    f.write("-1 -1 0 0 0 0 0 0\n")
                
    f.write("[signals]\n")
    for i in range(worldW):
        for j in range(worldH):
            if f"{i}:{j}" in signal_stuff:
                sig = signal_stuff[f"{i}:{j}"]
                f.write(f"{i} {j} {sig[0]} {sig[1]} {sig[2]}\n")
                f.write(f"{sig[3][0]} {sig[3][1]} {sig[3][2]} {sig[3][3]}\n")
                f.write(f"{sig[4][0]} {sig[4][1]} {sig[4][2]} {sig[4][3]}\n")
                f.write(f"{sig[5][0]} {sig[5][1]} {sig[5][2]} {sig[5][3]}\n")
                f.write(f"{sig[6][0]} {sig[6][1]} {sig[6][2]} {sig[6][3]}\n")

    
    f.write("-1 -1 0 0 0 0 0 0\n")
    
    f.write("[routes]\n")
    f.write(f"{len(routes)} {len(routes[0][0])}\n")
    for i in range(len(routes)):
        f.write(f"{routes[i][0]} {routes[i][1]} {int(routes[i][2], 16)}\n")


pg.quit()