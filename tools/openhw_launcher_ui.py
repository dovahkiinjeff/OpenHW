"""OpenHW's portable, concept-art launcher shell. No game rendering involved."""
from functools import lru_cache
from pathlib import Path
import ctypes
from ctypes import wintypes
import json
import math
import time
import os
import queue
import random
import threading
import sys
import tkinter as tk
from tkinter import ttk,filedialog,font as tkfont
from PIL import Image, ImageDraw, ImageTk

HW1_COLORS = dict(
    BG='#081218', PANEL='#0b1820', RAISED='#10242d', LINE='#29444e',
    INK='#e2e8e2', MUTED='#8ca4a9', GOLD='#e6ae45', CYAN='#73d4d2', GREEN='#91c6a0',
)
HWC_COLORS = dict(
    BG='#10070b', PANEL='#1b0b10', RAISED='#2c1119', LINE='#6f2c3a',
    INK='#fae9df', MUTED='#d4a9ab', GOLD='#f38374', CYAN='#ffb89e', GREEN='#eab09d',
)
HWC_ACCENTS = {
    '#f5c769': '#ffad91', '#1b3b45': '#501c2b', '#10232b': '#2a1119',
    '#294348': '#592332', '#172b33': '#32151d', '#36505a': '#602937',
    '#3c626a': '#813a45', '#314640': '#542330', '#ffe1a2': '#ffe6d0',
    '#142d35': '#3c1520', '#4b6a75': '#a66a73', '#66858e': '#b7858b',
    '#b7c9cb': '#e2b9b0', '#3a5b61': '#642c38', '#17313a': '#361721',
    '#233f49': '#51202a', '#8fb2e0': '#b68396',
}
THEMES = ('HW1', 'HWC')
HWC_ASSETS = ('beast-1000.png', 'beast-1440.png', 'beast-2200.png',
              'beast-emblem.png', 'beast-eye.json')
THEME_FILE = 'Development/Launcher/menu-theme.txt'
_theme_name = 'HW1'


def set_palette(theme):
    global _theme_name
    _theme_name = theme
    globals().update(HWC_COLORS if theme == 'HWC' else HW1_COLORS)


def tint(color):
    return HWC_ACCENTS.get(color, color) if _theme_name == 'HWC' else color


def palette_conversion(previous, current):
    beast = {**dict(zip(HW1_COLORS.values(), HWC_COLORS.values())), **HWC_ACCENTS}
    if previous == current:
        return {}
    return beast if current == 'HWC' else {value: key for key, value in beast.items()}


def read_theme(path):
    try:
        theme = path.read_text(encoding='utf-8').strip()
    except (OSError, UnicodeError):
        return 'HW1'
    return theme if theme in THEMES else 'HW1'


def gaze_position(phase, pointer, limits):
    if pointer is None:
        target_x = math.sin(phase * 0.83) * 0.64 + math.sin(phase * 1.69) * 0.22
        target_y = math.sin(phase * 0.71 + 0.9) * 0.48
    else:
        target_x, target_y = (math.tanh(pointer[0] / 180), math.tanh(pointer[1] / 140))
    length = max(1.0, math.hypot(target_x, target_y))
    return target_x / length * limits[0], target_y / length * limits[1]


set_palette('HW1')
BODY=('Rajdhani',-20); SMALL=('Rajdhani',-17); BOLD=('Rajdhani',-21,'bold')
MONO=('Share Tech Mono',-12); HEADING=('Rajdhani',-42,'bold')
AA = 4


def supersampled_layer(width, height):
    image = Image.new('RGBA', (width * AA, height * AA))
    return image, ImageDraw.Draw(image)


def pixels(points):
    return tuple(round(value * AA) for value in points)


def filtered(image):
    return image.resize((image.width // AA, image.height // AA), Image.Resampling.LANCZOS)


@lru_cache(maxsize=96)
def button_surface(width, height, theme, fill, edge, ink, accent, icon):
    image, draw = supersampled_layer(width, height)
    w, h, middle = width-1, height-1, height/2
    cut = min(6, (height-2)/4) if theme == 'HWC' else min(10, (height-2)/3)
    if theme == 'HWC':
        outline = pixels((1,cut, cut,1, w-cut,1, w-1,cut,
                          w-1,h-cut, w-cut,h-1, cut,h-1, 1,h-cut))
    else:
        outline = pixels((1,1, w-cut,1, w-1,cut, w-1,h-1, 1,h-1))
    draw.polygon(outline, fill=fill, outline=edge, width=AA)
    if accent:
        draw.line(pixels((3,cut+2, 3,h-cut-2)), fill=accent, width=AA)
    if icon == 'play':
        draw.polygon(pixels((w-34,middle-7, w-34,middle+7, w-22,middle)), fill=ink)
    elif icon == 'arrow':
        draw.line(pixels((w-38,middle, w-23,middle, w-30,middle-7)),
                  fill=ink, width=2*AA, joint='curve')
    else:
        draw.line(pixels((w-29,middle-4, w-24,middle, w-29,middle+4)), fill=ink, width=AA)
    return filtered(image)


@lru_cache(maxsize=24)
def chrome_symbol(kind, ink, accent=None):
    image, draw = supersampled_layer(32, 34)
    if kind == 'min':
        draw.line(pixels((9,15, 16,22, 23,15)), fill=ink, width=2*AA, joint='curve')
    elif kind == 'max':
        for dx in (-1,1):
            for dy in (-1,1):
                draw.line(pixels((16+dx*3,17+dy*9, 16+dx*9,17+dy*9, 16+dx*9,17+dy*3)), fill=ink, width=AA)
    elif kind == 'close':
        draw.arc(pixels((7,8,25,26)), 45, 315, fill=ink, width=2*AA)
        draw.line(pixels((16,5,16,16)), fill=ink, width=2*AA)
    elif kind == 'hwc':
        draw.line(pixels((1,3, 16,13, 31,3, 25,18, 16,30, 8,18, 1,3)), fill=ink, width=2*AA, joint='curve')
    else:
        draw.polygon(pixels((3,4,19,17,3,30,9,17)), fill=ink)
        draw.line(pixels((16,6,30,17,16,28)), fill=accent, width=AA)
    return filtered(image)


def iris_layer(radius):
    size = math.ceil(radius) * 2 + 6
    image, draw = supersampled_layer(size, size)
    center = size/2

    def disc(scale, fill, dx=0, dy=0):
        x, y = center + radius*dx, center + radius*dy
        r = radius*scale
        draw.ellipse(pixels((x-r,y-r,x+r,y+r)), fill=fill)

    disc(1, '#31201a')
    disc(.94, '#664536')
    disc(.88, '#86604a')
    rng = random.Random(7)
    for _ in range(175):
        angle = rng.uniform(0, math.tau)
        drift = rng.uniform(-.21, .21)
        start, end = rng.uniform(.33,.64), rng.uniform(.69,.9)
        steps = (start, (2*start+end)/3, (start+2*end)/3, end)
        coords = []
        for i, fraction in enumerate(steps):
            direction = angle + drift * i/3
            coords.extend((center + radius*fraction*math.cos(direction),
                           center + radius*fraction*math.sin(direction)))
        draw.line(pixels(coords), width=max(AA//2,round(radius*rng.uniform(.017,.04)*AA)),
                  fill=rng.choice(('#ab8062','#694637','#503124','#976147','#bb9272')))
    disc(.43, '#4c2c22')
    disc(.37, '#211511')
    disc(.33, '#100c0b')
    disc(.095, '#dfc8ad', .23, -.31)
    disc(.055, '#f3e4cf', .21, -.33)
    disc(.034, '#9e7b63', .18, .21)
    return image


def iris_frame(layer, dx, dy):
    if not (dx or dy):
        return filtered(layer)
    offset = Image.new('RGBA', layer.size)
    offset.paste(layer, (dx, dy))
    return filtered(offset)


def open_art(path):
    with Image.open(path) as image:
        return image.convert('RGBA')


@lru_cache(maxsize=8)
def rail_detail(height, color):
    image, draw = supersampled_layer(26, height)
    for x in (13,19):
        line = [coordinate for y in range(height) for coordinate in
                (x - 5*math.sin(y*math.tau*1.65/height), y)]
        draw.line(pixels(line), fill=color, width=2*AA)
    return filtered(image)

def concept_backdrop(canvas, source):
    """Use a build-tinted PNG and native Tk scaling, independent of Pillow DLLs."""
    try:
        original=tk.PhotoImage(file=str(source))
    except (OSError,tk.TclError):
        return
    state={'pending':None,'size':None,'photo':None,'item':None,'original':original}
    def paint():
        state['pending']=None
        width,height=canvas.winfo_width(),canvas.winfo_height()
        if min(width,height)<2 or state['size']==(width,height):return
        import math
        zoom=max(1,math.ceil(max(width/original.width(),height/original.height())))
        state['photo']=original.zoom(zoom) if zoom>1 else original
        if state['item'] is None:state['item']=canvas.create_image(width//2,height//2,anchor='center',image=state['photo'])
        else:
            canvas.coords(state['item'],width//2,height//2)
            canvas.itemconfigure(state['item'],image=state['photo'])
        canvas.tag_lower(state['item']);state['size']=(width,height)
    def resize(event=None):
        if state['pending'] is not None:canvas.after_cancel(state['pending'])
        state['pending']=canvas.after(100,paint)
    canvas.bind('<Configure>',resize,add='+')
    canvas._concept_backdrop=state

def load_fonts(folder):
    if os.name!='nt':return
    add=ctypes.windll.gdi32.AddFontResourceExW
    add.argtypes=[wintypes.LPCWSTR,wintypes.DWORD,ctypes.c_void_p];add.restype=ctypes.c_int
    for name in ('Rajdhani-Regular.ttf','Rajdhani-Bold.ttf','ShareTechMono-Regular.ttf'):
        if not add(str(folder/name),0x10,None):raise RuntimeError('Launcher font is missing: '+name)

def utility_font_folder(root):
    # Frozen utilities each own their versioned font files. An updater must
    # never overwrite fonts currently registered by the Launcher or Diagnostics.
    private=Path(sys.executable).resolve().parent/'Theme'
    return private if (private/'Rajdhani-Regular.ttf').is_file() else Path(root)/'Development/Launcher/Theme'

def label(parent,text,*,size=BODY,color=None,bg=None,**kwargs):
    return tk.Label(parent,text=text,font=size,fg=INK if color is None else color,
                    bg=PANEL if bg is None else bg,bd=0,anchor='w',**kwargs)

class Button(tk.Canvas):
    """Angular, keyboard-operable buttons drawn without native window controls."""
    def __init__(self,parent,text,command,*,primary=False,width=220,height=46,icon='',**kwargs):
        super().__init__(parent,width=width,height=height,bg=kwargs.pop('bg',PANEL),bd=0,highlightthickness=0,takefocus=1,cursor='hand2',**kwargs)
        self.text=text;self.command=command;self.primary=primary;self.icon=icon;self.hover=False;self.focused=False
        self.backdrop = self.surface = None
        self.bind('<Configure>',self.paint);self.bind('<Enter>',lambda e:self.state(True));self.bind('<Leave>',lambda e:self.state(False))
        self.bind('<FocusIn>',lambda e:self.focus(True));self.bind('<FocusOut>',lambda e:self.focus(False))
        self.bind('<ButtonRelease-1>',lambda e:self.invoke());self.bind('<Return>',lambda e:self.invoke());self.bind('<space>',lambda e:self.invoke())
    def configure(self,cnf=None,**kwargs):
        # This is a Canvas, so Tk does not implement Button's text/command
        # options. Keep those in our drawing model instead of forwarding them
        # to Tcl (which raises "unknown option -text").
        if cnf is None and not kwargs:return super().configure()
        if isinstance(cnf,str):return super().configure(cnf,**kwargs)
        options=dict(cnf or {});options.update(kwargs);redraw=False
        for name in ('text','command','primary','icon'):
            if name in options:setattr(self,name,options.pop(name));redraw=True
        result=super().configure(**options) if options else None
        if redraw and hasattr(self,'text'):self.paint()
        return result
    config=configure
    def state(self,value):self.hover=value;self.paint()
    def focus(self,value):self.focused=value;self.paint()
    def invoke(self):self.focus_set();self.command();return 'break'
    def paint(self,event=None):
        w, h = self.winfo_width(), self.winfo_height()
        if min(w,h) < 12:
            return
        if _theme_name == 'HWC':
            fill = ('#60242f' if self.hover else '#431720') if self.primary else (
                '#3b1920' if self.hover else '#221017')
            edge = CYAN if self.focused else GOLD if self.hover else '#ab5659' if self.primary else LINE
            ink, accent = INK, GOLD if self.primary else None
        else:
            fill = ('#f5c769' if self.hover else GOLD) if self.primary else ('#1b3b45' if self.hover else '#10232b')
            edge = CYAN if self.focused else GOLD if self.primary or self.hover else LINE
            ink, accent = BG if self.primary else INK, None
        surface = button_surface(w, h, _theme_name, fill, edge, ink, accent, self.icon)
        if self.backdrop:
            art, left, top = self.backdrop
            x, y = self.winfo_x()-left, self.winfo_y()-top
            backing = Image.new('RGBA', (w,h), self.cget('background'))
            # Use the same artwork pixels behind the control's chamfered corners.
            bounds = (max(0,x), max(0,y), min(art.width,x+w), min(art.height,y+h))
            if bounds[2] > bounds[0] and bounds[3] > bounds[1]:
                backing.paste(art.crop(bounds), (bounds[0]-x,bounds[1]-y))
            surface = Image.alpha_composite(backing, surface)
        self.surface = ImageTk.PhotoImage(surface, master=self)
        self.delete('all')
        self.create_image(0,0,image=self.surface,anchor='nw')
        self.create_text(20,h//2,text=self.text,fill=ink,font=BOLD if self.primary else SMALL,anchor='w')

class Toggle(tk.Canvas):
    def __init__(self,parent,variable,*,numeric=False):
        super().__init__(parent,width=118,height=34,bg=RAISED,highlightthickness=0,takefocus=1,cursor='hand2')
        self.variable=variable;self.numeric=numeric
        variable.trace_add('write',lambda *a:self.paint());self.bind('<Configure>',self.paint)
        self.bind('<Button-1>',lambda e:self.toggle());self.bind('<space>',lambda e:self.toggle())
        self.bind('<FocusIn>',self.paint);self.bind('<FocusOut>',self.paint)
    def toggle(self):
        enabled=self.variable.get() in ('1','TRUE')
        self.variable.set(('0' if enabled else '1') if self.numeric else ('FALSE' if enabled else 'TRUE'));return 'break'
    def paint(self,event=None):
        self.delete('all');on=self.variable.get() in ('1','TRUE')
        self.create_rectangle(1,5,61,28,fill=tint('#294348') if on else tint('#172b33'),outline=CYAN if self.focus_get()==self else LINE)
        x=36 if on else 7;self.create_rectangle(x,9,x+19,24,fill=GOLD if on else MUTED,outline='')
        self.create_text(77,17,text='ON' if on else 'OFF',fill=INK if on else MUTED,font=MONO,anchor='w')

class Chrome:
    def __init__(self,window,close,*,title='OPENHW / LAUNCH CONTROL',height=62,main=False):
        self.window=window;self.close=close;self.main=main;self.restore=None;self.drag=None;self.resizing=None
        window.overrideredirect(True)
        self.bar=tk.Canvas(window,height=height,bg=BG,highlightthickness=0,cursor='fleur')
        self.bar.pack(fill='x',padx=2,pady=(2,0));self.title=title
        self.emblem=None
        self.bar.bind('<Configure>',self.draw);self.bar.bind('<ButtonPress-1>',self.press)
        self.bar.bind('<B1-Motion>',self.move);self.bar.bind('<ButtonRelease-1>',lambda e:setattr(self,'drag',None))
        if main:self.bar.bind('<Double-Button-1>',lambda e:self.maximize())
        window.protocol('WM_DELETE_WINDOW',close)
        def request_close(event):close();return 'break'
        window.bind('<Alt-F4>',request_close);window.bind('<Escape>',request_close if not main else lambda e:None)
        if main:
            window.bind('<Motion>',self.cursor,add='+');window.bind('<ButtonPress-1>',self.resize_start,add='+')
            window.bind('<B1-Motion>',self.resize_move,add='+');window.bind('<ButtonRelease-1>',lambda e:setattr(self,'resizing',None),add='+')
    def draw(self,event=None):
        c=self.bar;c.delete('all');w=c.winfo_width();h=c.winfo_height()
        self.symbols=[]

        def symbol(x, kind, color, tags=()):
            icon = ImageTk.PhotoImage(chrome_symbol(kind,color,CYAN), master=c)
            self.symbols.append(icon)
            c.create_image(x,h//2,image=icon,tags=tags)

        c.create_line(0,h-1,w,h-1,fill=LINE)
        if self.emblem is not None:
            c.create_image(35,h//2,image=self.emblem)
        else:
            symbol(35,_theme_name.lower(),GOLD)
        c.create_text(66,h//2,text=self.title,fill=INK,font=('Rajdhani',-24,'bold'),anchor='w')
        if self.main:
            for center,kind in ((w-133,'min'),(w-83,'max'),(w-33,'close')):
                c.create_rectangle(center-21,12,center+21,h-12,fill=tint('#10232b'),outline=LINE,tags=kind)
                symbol(center,kind,GOLD if kind=='close' else CYAN,tags=kind)
                c.tag_bind(kind,'<Enter>',lambda e,k=kind:self.hover(k,True))
                c.tag_bind(kind,'<Leave>',lambda e,k=kind:self.hover(k,False))
        else:
            c.create_text(w-27,h//2,text='BACK',fill=GOLD,font=MONO,anchor='e',tags='close')
    def hover(self,kind,active):
        self.bar.configure(cursor='hand2' if active else 'fleur')
        if self.main:
            hint={'min':'MINIMIZE','max':'RESTORE WINDOW' if self.restore else 'EXPAND WINDOW','close':'CLOSE LAUNCHER'}
            self.bar.itemconfigure('window-hint',text=hint[kind] if active else 'FLEET OPERATIONS',fill=CYAN if active else MUTED)
    def press(self,event):
        w=self.bar.winfo_width()
        if self.main and event.x>w-158:
            if event.x>w-55:self.close()
            elif event.x>w-107:self.maximize()
            else:self.minimize()
            return 'break'
        if not self.main and event.x>w-80:self.close();return 'break'
        if not self.restore:self.drag=(event.x_root-self.window.winfo_x(),event.y_root-self.window.winfo_y())
    def move(self,event):
        if self.drag:self.window.geometry(f'+{event.x_root-self.drag[0]}+{event.y_root-self.drag[1]}')
    def hwnd(self):
        user=ctypes.windll.user32;user.GetParent.argtypes=[wintypes.HWND];user.GetParent.restype=wintypes.HWND
        return user.GetParent(self.window.winfo_id()) or self.window.winfo_id()
    def taskbar(self):
        if os.name!='nt':return
        user=ctypes.windll.user32;get=user.GetWindowLongPtrW;put=user.SetWindowLongPtrW
        get.argtypes=[wintypes.HWND,ctypes.c_int];get.restype=ctypes.c_ssize_t
        put.argtypes=[wintypes.HWND,ctypes.c_int,ctypes.c_ssize_t];put.restype=ctypes.c_ssize_t
        hwnd=self.hwnd();put(hwnd,-20,(get(hwnd,-20)&~0x80)|0x40000)
        user.SetWindowPos.argtypes=[wintypes.HWND,wintypes.HWND,ctypes.c_int,ctypes.c_int,ctypes.c_int,ctypes.c_int,wintypes.UINT]
        user.SetWindowPos(hwnd,None,0,0,0,0,0x27|0x10)
    def minimize(self):
        if os.name=='nt':
            user=ctypes.windll.user32;user.ShowWindow.argtypes=[wintypes.HWND,ctypes.c_int];user.ShowWindow(self.hwnd(),6)
    def maximize(self):
        if self.restore:self.window.geometry(self.restore);self.restore=None;return
        self.restore=self.window.geometry()
        if os.name=='nt':
            class Info(ctypes.Structure):_fields_=[('size',wintypes.DWORD),('monitor',wintypes.RECT),('work',wintypes.RECT),('flags',wintypes.DWORD)]
            user=ctypes.windll.user32;user.MonitorFromWindow.argtypes=[wintypes.HWND,wintypes.DWORD];user.MonitorFromWindow.restype=wintypes.HANDLE
            data=Info();data.size=ctypes.sizeof(data);user.GetMonitorInfoW.argtypes=[wintypes.HANDLE,ctypes.POINTER(Info)]
            user.GetMonitorInfoW(user.MonitorFromWindow(self.hwnd(),2),ctypes.byref(data));r=data.work
            self.window.geometry(f'{r.right-r.left}x{r.bottom-r.top}+{r.left}+{r.top}')
        else:self.window.geometry(f'{self.window.winfo_screenwidth()}x{self.window.winfo_screenheight()}+0+0')
    def edge(self,event):
        x=event.x_root-self.window.winfo_rootx();y=event.y_root-self.window.winfo_rooty();w=self.window.winfo_width();h=self.window.winfo_height()
        return ('w' if x<7 else 'e' if x>w-7 else '')+('n' if y<7 else 's' if y>h-7 else '')
    def cursor(self,event):
        if self.restore:return
        edges=self.edge(event);cursors={'w':'sb_h_double_arrow','e':'sb_h_double_arrow','n':'sb_v_double_arrow','s':'sb_v_double_arrow','wn':'top_left_corner','en':'top_right_corner','ws':'bottom_left_corner','es':'bottom_right_corner'}
        self.window.configure(cursor=cursors.get(edges,''))
    def resize_start(self,event):
        edges=self.edge(event)
        if edges and not self.restore:
            self.resizing=(edges,event.x_root,event.y_root,self.window.winfo_x(),self.window.winfo_y(),self.window.winfo_width(),self.window.winfo_height());return 'break'
    def resize_move(self,event):
        if not self.resizing:return
        edges,sx,sy,x,y,w,h=self.resizing;dx=event.x_root-sx;dy=event.y_root-sy
        if 'e' in edges:w=max(980,w+dx)
        if 's' in edges:h=max(650,h+dy)
        if 'w' in edges:delta=min(dx,w-980);x+=delta;w-=delta
        if 'n' in edges:delta=min(dy,h-650);y+=delta;h-=delta
        self.window.geometry(f'{w}x{h}+{x}+{y}');return 'break'

class App:
    def __init__(self,root,backend,*,preview=False):
        self.root=Path(root).resolve();self.api=backend;self.preview=preview
        backend.updater.detect_version(self.root)
        self.theme=backend.safe(self.root,'Development/Launcher/Theme');load_fonts(utility_font_folder(self.root))
        self.theme_file=backend.safe(self.root,THEME_FILE)
        self.launcher_theme=read_theme(self.theme_file)
        set_palette(self.launcher_theme)
        self.window=tk.Tk();self.window.withdraw();self.window.title('OpenHW Launcher');self.window.configure(bg=LINE)
        self.window.tk.call('tk','scaling',1.0)
        for name in ('TkDefaultFont','TkTextFont','TkMenuFont','TkHeadingFont','TkCaptionFont'):
            tkfont.nametofont(name).configure(family='Rajdhani',size=-20)
        self.style=ttk.Style();self.style.theme_use('clam');self.configure_styles()
        self.config=backend.Configuration(self.root);self.mods=backend.read_mods(self.root)
        self.variables={};self.original={};self.widgets={};self.wraps=[];self.choices={}
        self.messages=queue.Queue();self.responses=queue.Queue();self.busy=False;self.channel_fetching=False;self.tab='play';self.modal=None
        self.version=backend.updater.detect_version(self.root);self.status=tk.StringVar(value='READY FOR DEPLOYMENT')
        self.chrome=Chrome(self.window,self.close,title='OPENHW   /   FLEET COMMAND',main=True)
        self.make_theme_selector()
        self.shell=tk.Frame(self.window,bg=PANEL);self.shell.pack(fill='both',expand=True,padx=2)
        self.rail=tk.Canvas(self.shell,width=204,bg=BG,highlightthickness=0);self.rail.pack(side='left',fill='y')
        self.rail.bind('<Configure>',self.draw_rail);self.rail.bind('<ButtonRelease-1>',self.rail_click)
        self.body=tk.Frame(self.shell,bg=PANEL);self.body.pack(side='left',fill='both',expand=True)
        self.pages={}
        for name in ('play','settings','mods','system'):
            self.pages[name]=tk.Frame(self.body,bg=PANEL)
        self.art=tuple(open_art(self.theme/f'hangar-{size}.png') for size in (1000,1440,2200))
        self.hero_artwork = None
        self.hero_photo = None
        self.mark=tk.PhotoImage(file=str(self.theme/'mark.png'))
        self.hwc_art = None
        self.beast_mark = self.beast_header_mark = None
        self.eye = None
        self.gaze_offset = (0.0, 0.0)
        self.apply_theme_branding()
        self.make_play();self.make_settings();self.make_mods();self.make_system();self.make_footer();self.show('play');self.status.set('READY FOR DEPLOYMENT / Fleet systems online.')
        self.window.bind_all('<MouseWheel>',self.wheel)
        self.window.bind('<Control-s>',lambda e:self.guarded(self.save))
        width=min(1280,self.window.winfo_screenwidth()-80);height=min(820,self.window.winfo_screenheight()-90)
        width=max(980,width);height=max(650,height)
        x=(self.window.winfo_screenwidth()-width)//2;y=(self.window.winfo_screenheight()-height)//2
        self.window.geometry(f'{width}x{height}+{x}+{y}' if not preview else f'{width}x{height}-32000-32000')
        self.window.minsize(980,650);self.window.update_idletasks()
        if not preview:
            self.window.deiconify();self.window.update_idletasks();self.chrome.taskbar();self.window.after(120,self.chrome.taskbar)
            self.window.after(100,self.poll);self.window.after(1200,self.check_channel)
            self.window.after(50,self.update_gaze)

    def make_theme_selector(self):
        self.theme_choice = tk.StringVar(value=self.launcher_theme)
        holder = tk.Frame(self.chrome.bar,bg=BG)
        holder.place(relx=1.0,rely=0.5,x=-176,anchor='e')
        label(holder,'THEME',size=MONO,color=MUTED,bg=BG).pack(side='left',padx=(0,9))
        dropdown = ttk.Combobox(holder,textvariable=self.theme_choice,values=THEMES,
                                state='readonly',width=5,font=SMALL)
        dropdown.pack(side='left')
        dropdown.bind('<<ComboboxSelected>>',self.switch_theme)

    def load_beast_art(self):
        if self.hwc_art is None:
            try:
                art = tuple(open_art(self.theme/name) for name in HWC_ASSETS[:3])
                mark = open_art(self.theme/'beast-emblem.png')
                eye = json.loads((self.theme/'beast-eye.json').read_text(encoding='utf-8'))
                self.eye_layout = tuple(float(eye[key]) for key in ('x','y','radius','travel_x','travel_y'))
                if not all(0 < value < 1 for value in self.eye_layout):
                    raise ValueError('Invalid eye placement')
                self.hwc_art = art
                self.beast_mark = ImageTk.PhotoImage(mark, master=self.window)
                mark.thumbnail((35,39), Image.Resampling.LANCZOS)
                self.beast_header_mark = ImageTk.PhotoImage(mark, master=self.window)
            except (OSError, ValueError, KeyError, tk.TclError):
                self.hwc_art = ()
        return self.hwc_art

    def apply_theme_branding(self):
        beast = self.launcher_theme == 'HWC'
        if beast:
            self.load_beast_art()
        self.chrome.emblem = self.beast_header_mark if beast else None
        self.chrome.title = 'OPENHW   /   CATACLYSM' if beast else 'OPENHW   /   FLEET COMMAND'
        self.window.iconphoto(True,self.beast_header_mark if beast and self.beast_header_mark else self.mark)

    def switch_theme(self,event=None):
        theme = self.theme_choice.get()
        if theme not in THEMES or theme == self.launcher_theme:
            return
        try:
            self.api.atomic_write(self.theme_file,(theme+'\n').encode('utf-8'))
        except Exception as error:
            self.theme_choice.set(self.launcher_theme)
            self.status.set('THEME / Could not save the selection. '+str(error))
            return
        convert = palette_conversion(self.launcher_theme,theme)
        self.launcher_theme = theme
        set_palette(theme)
        self.configure_styles()
        self.recolor_widgets(self.window,convert)
        self.apply_theme_branding()
        self.chrome.draw()
        self.draw_rail()
        self.draw_hero()
        self.draw_progress()

    def recolor_widgets(self,widget,convert):
        keys = widget.keys()
        for option in ('background','foreground','activebackground','activeforeground',
                       'insertbackground','selectbackground','selectforeground',
                       'highlightbackground','highlightcolor'):
            if option in keys:
                before = str(widget.cget(option)).lower()
                if before in convert:
                    widget.configure(**{option:convert[before]})
        if isinstance(widget,(Button,Toggle)):
            widget.paint()
        if isinstance(widget,ttk.Combobox):
            existing = str(widget)+'.popdown.f.l'
            if widget.tk.call('winfo','exists',existing):
                widget.tk.call(existing,'configure','-background',RAISED,'-foreground',INK,
                    '-selectbackground',tint('#36505a'),'-selectforeground',GOLD)
        for child in widget.winfo_children():
            self.recolor_widgets(child,convert)

    def configure_styles(self):
        s=self.style;s.configure('.',background=PANEL,foreground=INK,font=BODY,borderwidth=0)
        s.configure('TCombobox',fieldbackground=RAISED,background=RAISED,foreground=INK,arrowcolor=GOLD,bordercolor=LINE,lightcolor=LINE,darkcolor=LINE,padding=8,arrowsize=16)
        s.map('TCombobox',fieldbackground=[('readonly',RAISED)],foreground=[('readonly',INK)],selectbackground=[('readonly',RAISED)],selectforeground=[('readonly',INK)],bordercolor=[('focus',CYAN)])
        self.window.option_add('*TCombobox*Listbox.background',RAISED);self.window.option_add('*TCombobox*Listbox.foreground',INK)
        self.window.option_add('*TCombobox*Listbox.selectBackground',tint('#36505a'));self.window.option_add('*TCombobox*Listbox.selectForeground',GOLD)
        self.window.option_add('*TCombobox*Listbox.font',BODY)
        s.configure('Vertical.TScrollbar',background=tint('#3c626a'),troughcolor=BG,bordercolor=PANEL,lightcolor=tint('#3c626a'),darkcolor=tint('#3c626a'),arrowcolor=MUTED,width=9,arrowsize=10)
        s.map('Vertical.TScrollbar',background=[('active',CYAN)])
        s.configure('Treeview',background=RAISED,fieldbackground=RAISED,foreground=INK,font=BODY,rowheight=48,borderwidth=0)
        s.layout('Treeview',[('Treeview.treearea',{'sticky':'nswe'})])
        s.configure('Treeview.Heading',background=BG,foreground=MUTED,font=MONO,relief='flat',padding=12)
        s.map('Treeview',background=[('selected',tint('#314640'))],foreground=[('selected',tint('#ffe1a2'))])
    def draw_rail(self,event=None):
        c=self.rail;c.delete('all');h=c.winfo_height();c.create_line(203,0,203,h,fill=LINE)
        if self.launcher_theme == 'HWC':
            self.rail_texture = ImageTk.PhotoImage(rail_detail(h, RAISED), master=c)
            c.create_image(177,0,image=self.rail_texture,anchor='nw')
        c.create_text(25,34,text='COMMAND INTERFACE',fill=MUTED,font=MONO,anchor='w')
        names=[('play','DEPLOY'),('settings','CONFIGURATION'),('mods','MOD LOADOUT'),('system','SHIP SYSTEMS')]
        for i,(key,text) in enumerate(names):
            y=80+i*78;active=key==self.tab
            if active:
                c.create_rectangle(0,y-24,203,y+35,fill=tint('#142d35'),outline='');c.create_rectangle(0,y-24,3,y+35,fill=GOLD,outline='')
            c.create_text(25,y-4,text=f'0{i+1}',fill=GOLD if active else tint('#4b6a75'),font=MONO,anchor='w')
            c.create_text(25,y+20,text=text,fill=INK if active else MUTED,font=('Rajdhani',-21,'bold'),anchor='w')
        c.create_line(25,h-130,178,h-130,fill=LINE)
        c.create_text(25,h-105,text='LOCAL INSTALLATION',fill=MUTED,font=MONO,anchor='w')
        c.create_text(25,h-79,text='OPENHW '+self.api.updater.display_version(self.version),fill=GOLD,font=('Rajdhani',-20,'bold'),anchor='w')
        c.create_text(25,h-49,text='PORTABLE / WINDOWS 64',fill=tint('#66858e'),font=('Share Tech Mono',-10),anchor='w')
    def rail_click(self,event):
        for i,key in enumerate(('play','settings','mods','system')):
            if 56+i*78<=event.y<=115+i*78:self.show(key);return
    def show(self,name):
        self.tab=name
        for page in self.pages.values():page.pack_forget()
        self.pages[name].pack(fill='both',expand=True);self.draw_rail()
    def page_heading(self,page,title,subtitle):
        header=tk.Frame(page,bg=PANEL);header.pack(fill='x',padx=34,pady=(26,18))
        label(header,title,size=HEADING).pack(anchor='w');label(header,subtitle,size=MONO,color=MUTED).pack(anchor='w',pady=(2,0))
        return header
    def make_play(self):
        self.hero=tk.Canvas(self.pages['play'],bg=PANEL,highlightthickness=0);self.hero.pack(fill='both',expand=True)
        self.hero.bind('<Configure>',self.draw_hero)
        self.play_button=Button(self.hero,'PLAY OPENHW',lambda:self.guarded(self.launch),primary=True,width=352,height=72,icon='play')
        self.diag_button=Button(self.hero,'LAUNCH WITH DIAGNOSTICS',lambda:self.guarded(lambda:self.launch(True)),width=352,height=46)
        self.cata_path_button=Button(self.hero,'SELECT CATA DATA PATH',lambda:self.guarded(self.select_cataclysm_data),width=220,height=36)
        self.cata_path_button.place(relx=1,x=-24,y=24,anchor='ne',width=220,height=36)
        renderer=tk.Frame(self.hero,bg=RAISED,padx=10,pady=6)
        renderer.place(relx=1,x=-24,y=70,anchor='ne',width=220)
        label(renderer,'GRAPHICS API',size=MONO,color=MUTED,bg=RAISED).pack(anchor='w',pady=(0,2))
        setting=next(row for row in self.api.SETTINGS if row['key']=='graphicsApi')
        options=setting['choices']
        value=self.config.values.get('graphicsApi',setting['default'])
        self.renderer_choice=tk.StringVar(value=options.get(value,options[setting['default']]))
        dropdown=ttk.Combobox(renderer,textvariable=self.renderer_choice,values=list(options.values()),
                              state='readonly',font=SMALL)
        dropdown.pack(fill='x')
        dropdown.bind('<<ComboboxSelected>>',lambda event:self.select_renderer(options))
    def select_renderer(self,options):
        key='graphicsApi'
        previous=self.variables[key].get()
        value=next(key for key,label in options.items() if label==self.renderer_choice.get())
        def save_renderer():
            self.config.save({key:value})
            self.variables[key].set(value)
            self.original[key]=value
            self.status.set('GRAPHICS API SAVED / Applies on next launch.')
            return True
        if not self.guarded(save_renderer):
            self.renderer_choice.set(options.get(previous,options['0']))
    def draw_hero(self,event=None):
        c=self.hero;c.delete('scene');w=c.winfo_width();h=c.winfo_height()
        beast = self.launcher_theme == 'HWC'
        art_index = 0 if w<=960 else 1 if w<=1500 else 2
        self.eye = None
        self.iris_frames = {}
        art_set = self.hwc_art if beast else self.art
        backdrop = None
        if art_set:
            art = art_set[art_index]
            if art is not self.hero_artwork:
                self.hero_photo = ImageTk.PhotoImage(art, master=c)
                self.hero_artwork = art
            left, top = w-art.width, h//2-art.height//2
            c.create_image(left,top,image=self.hero_photo,anchor='nw',tags='scene')
            backdrop = (art, left, top)
            if beast:
                self.draw_eye(c,art,left,top)
        if beast:
            c.create_line(36,40,76,40,fill=GOLD,width=2,tags='scene')
            c.create_text(88,40,text='CATACLYSM',fill=CYAN,font=MONO,anchor='w',tags='scene')
            c.create_text(32,118,text='OPENHW',fill=INK,font=('Rajdhani',-94,'bold'),anchor='w',tags='scene')
            c.create_text(38,184,text='"We Live..."',fill=GOLD,font=('Rajdhani',-29,'bold'),anchor='w',tags='scene')
            if self.beast_mark:
                c.create_image(38,212,image=self.beast_mark,anchor='nw',tags='scene')
        else:
            c.create_line(36,40,76,40,fill=GOLD,width=2,tags='scene')
            c.create_text(88,40,text='BRIDGE // STANDING BY',fill=CYAN,font=MONO,anchor='w',tags='scene')
            c.create_text(32,118,text='OPENHW',fill=INK,font=('Rajdhani',-94,'bold'),anchor='w',tags='scene')
            c.create_text(38,183,text='T H E   J O U R N E Y   H O M E',fill=GOLD,font=('Rajdhani',-20,'bold'),anchor='w',tags='scene')
        y=max(316,min(h-158,393)) if beast else max(335,min(h-180,393))
        self.play_button.place(x=38,y=y,width=352,height=52 if beast else 72)
        self.diag_button.place(x=38,y=y+(62 if beast else 84),width=352,height=52 if beast else 46)
        for button in (self.play_button, self.diag_button, self.cata_path_button):
            button.backdrop = backdrop
            button.paint()
        c.create_text(39,h-28,text='BUILD '+self.api.updater.display_version(self.version)+'   /   FLEET SYSTEMS ONLINE',fill=GREEN,font=MONO,anchor='w',tags='scene')
        if not beast:
            c.create_text(w-24,h-28,text='ARCHIVE  /  HANGAR STUDY',fill=tint('#b7c9cb'),font=('Share Tech Mono',-10),anchor='e',tags='scene')
        c.tag_lower('scene')

    def draw_eye(self,canvas,art,left,top):
        u,v,r,travel_x,travel_y = self.eye_layout
        x,y = left+art.width*u, top+art.height*v
        self.eye = ((x,y),(art.width*travel_x,art.height*travel_y))
        self.iris_layer = iris_layer(art.width*r)
        self.iris_item = canvas.create_image(x,y,anchor='nw',tags='scene')
        self.gaze_offset = (0.0,0.0)
        self.iris_phase = None
        self.place_iris()

    def place_iris(self):
        center, _ = self.eye
        half = self.iris_layer.width // (2*AA)
        x, dx = divmod(round((center[0]+self.gaze_offset[0]-half)*AA), AA)
        y, dy = divmod(round((center[1]+self.gaze_offset[1]-half)*AA), AA)
        phase = (dx,dy)
        if phase != self.iris_phase:
            if phase not in self.iris_frames:
                frame = iris_frame(self.iris_layer, dx, dy)
                self.iris_frames[phase] = ImageTk.PhotoImage(frame, master=self.hero)
            self.hero.itemconfigure(self.iris_item, image=self.iris_frames[phase])
            self.iris_phase = phase
        self.hero.coords(self.iris_item, x, y)

    def update_gaze(self):
        if self.eye is None or not self.hero.winfo_viewable():
            self.window.after(180,self.update_gaze)
            return
        center,limits = self.eye
        px,py = self.hero.winfo_pointerxy()
        px -= self.hero.winfo_rootx()
        py -= self.hero.winfo_rooty()
        pointer = (px-center[0], py-center[1]) if (
            0 <= px < self.hero.winfo_width() and 0 <= py < self.hero.winfo_height()) else None
        target = gaze_position(time.monotonic(),pointer,limits)
        dx,dy = ((target[i]-self.gaze_offset[i])*.18 for i in (0,1))
        self.gaze_offset = self.gaze_offset[0]+dx, self.gaze_offset[1]+dy
        self.place_iris()
        self.window.after(34,self.update_gaze)

    def entry(self,parent,variable,width=24,secret=False):
        frame=tk.Frame(parent,bg=LINE,padx=1,pady=1)
        entry=tk.Entry(frame,textvariable=variable,font=BODY,bg=RAISED,fg=INK,insertbackground=GOLD,relief='flat',bd=0,width=width,
            selectbackground=tint('#3a5b61'),selectforeground=INK,highlightthickness=0,show='*' if secret else '')
        entry.pack(fill='both',expand=True,ipadx=10,ipady=7)
        entry.bind('<FocusIn>',lambda e:frame.configure(bg=CYAN));entry.bind('<FocusOut>',lambda e:frame.configure(bg=LINE))
        return frame
    def make_settings(self):
        page=self.pages['settings'];header=self.page_heading(page,'CONFIGURATION','TUNE YOUR EXPERIENCE  /  CHANGES APPLY ON NEXT LAUNCH')
        Button(header,'SAVE SETTINGS',lambda:self.guarded(self.save),width=180,height=42,primary=True).place(relx=1,x=0,y=0,anchor='ne')
        toolbar=tk.Frame(page,bg=PANEL);toolbar.pack(fill='x',padx=34,pady=(0,12))
        self.group=tk.StringVar(value='All settings');self.search=tk.StringVar()
        groups=['All settings']+list(dict.fromkeys(row['group'] for row in self.api.SETTINGS))
        ttk.Combobox(toolbar,textvariable=self.group,values=groups,state='readonly',width=24,font=SMALL).pack(side='left')
        label(toolbar,'FIND',size=MONO,color=MUTED).pack(side='left',padx=(18,12))
        self.entry(toolbar,self.search).pack(side='left',fill='x',expand=True)
        area=tk.Frame(page,bg=PANEL);area.pack(fill='both',expand=True,padx=(34,24),pady=(0,18))
        self.settings_canvas=tk.Canvas(area,bg=PANEL,highlightthickness=0)
        scroll=ttk.Scrollbar(area,orient='vertical',command=self.settings_canvas.yview)
        self.settings_canvas.configure(yscrollcommand=scroll.set);scroll.pack(side='right',fill='y',padx=(12,0));self.settings_canvas.pack(side='left',fill='both',expand=True)
        self.rows=tk.Frame(self.settings_canvas,bg=PANEL);inner=self.settings_canvas.create_window(0,0,window=self.rows,anchor='nw')
        self.rows.bind('<Configure>',lambda e:self.settings_canvas.configure(scrollregion=self.settings_canvas.bbox('all')))
        def resize(event):
            self.settings_canvas.itemconfigure(inner,width=event.width)
            for item in self.wraps:item.configure(wraplength=max(150,event.width-340))
        self.settings_canvas.bind('<Configure>',resize)
        for index,row in enumerate(self.api.SETTINGS):
            key=row['key'];value=self.config.values.get(key,str(row.get('default','0')))
            if row['kind']=='bool':value=('1' if value in ('TRUE','1') else '0') if row.get('numeric_bool') else ('TRUE' if value in ('TRUE','1') else 'FALSE')
            variable=tk.StringVar(value=value);self.variables[key]=variable;self.original[key]=value
            frame=tk.Frame(self.rows,bg=RAISED,padx=16,pady=12);frame.columnconfigure(0,weight=1)
            name=label(frame,row['label'],size=BOLD,bg=RAISED,wraplength=380);name.grid(row=0,column=0,sticky='w');self.wraps.append(name)
            if row.get('help'):
                helptext=label(frame,row['help'],size=SMALL,color=MUTED,bg=RAISED,wraplength=380,justify='left');helptext.grid(row=1,column=0,sticky='w',pady=(3,0));self.wraps.append(helptext)
            if row['kind']=='bool':control=Toggle(frame,variable,numeric=row.get('numeric_bool',False))
            elif row['kind']=='color':
                def hexvalue(v):n=int(v);return '#%02x%02x%02x'%(n&255,n>>8&255,n>>16&255)
                control=Button(frame,hexvalue(value).upper(),lambda:None,width=250,height=40,bg=RAISED)
                def pick(v=variable,c=control):
                    chosen=self.pick_color(hexvalue(v.get()))
                    if chosen:
                        v.set(str(int(chosen[1:3],16)|(int(chosen[3:5],16)<<8)|(int(chosen[5:7],16)<<16)|0xff000000));c.text=chosen.upper();c.paint()
                control.command=lambda f=pick:self.guarded(f)
            elif 'choices' in row or key=='voiceLanguage':
                options=self.api.launcher_languages.available(self.root) if key=='voiceLanguage' else row['choices']
                display=self.renderer_choice if key=='graphicsApi' else tk.StringVar(value=options.get(value,value))
                control=ttk.Combobox(frame,textvariable=display,values=list(options.values()),state='readonly',width=29,font=SMALL)
                control.bind('<<ComboboxSelected>>',lambda e,v=variable,d=display,o=options:v.set(next(k for k,t in o.items() if t==d.get())))
                self.choices[key]=(control,display,options)
            else:control=self.entry(frame,variable,width=23,secret=key=='PlayerPassword')
            control.grid(row=0,column=1,rowspan=2,sticky='e',padx=(24,0));self.widgets[key]=frame
        self.group.trace_add('write',self.filter_settings);self.search.trace_add('write',self.filter_settings);self.filter_settings()
    def filter_settings(self,*args):
        for row in self.api.SETTINGS:
            frame=self.widgets[row['key']]
            if (self.group.get()=='All settings' or self.group.get()==row['group']) and self.search.get().casefold() in (row['label']+' '+row['key']).casefold():frame.pack(fill='x',pady=(0,3))
            else:frame.pack_forget()
        self.settings_canvas.yview_moveto(0)
    def wheel(self,event):
        if self.tab=='settings' and not self.modal and not isinstance(event.widget,ttk.Combobox):self.settings_canvas.yview_scroll(-int(event.delta/120),'units')
        elif self.tab=='system' and not self.modal:self.system_canvas.yview_scroll(-int(event.delta/120),'units')
    def make_mods(self):
        page=self.pages['mods'];self.page_heading(page,'MOD LOADOUT','ENABLE. ARRANGE. DEPLOY.  /  LATER ENTRIES TAKE PRIORITY')
        bar=tk.Frame(page,bg=PANEL);bar.pack(fill='x',padx=34,pady=(0,16))
        label(bar,'ACTIVE PACKAGES',size=MONO,color=GOLD).pack(side='left')
        self.mod_count=label(bar,'',size=MONO,color=MUTED);self.mod_count.pack(side='right')
        box=tk.Frame(page,bg=LINE,padx=1,pady=1);box.pack(fill='both',expand=True,padx=34)
        self.tree=ttk.Treeview(box,columns=('order','state','name'),show='headings',selectmode='browse')
        for key,title,width in (('order','ORDER',80),('state','STATUS',130),('name','MOD PACKAGE',460)):
            self.tree.heading(key,text=title,anchor='w');self.tree.column(key,width=width,anchor='w',stretch=key=='name')
        scrollbar=ttk.Scrollbar(box,orient='vertical',command=self.tree.yview);self.tree.configure(yscrollcommand=scrollbar.set)
        scrollbar.pack(side='right',fill='y');self.tree.pack(fill='both',expand=True)
        self.tree.tag_configure('on',foreground=GREEN);self.tree.tag_configure('off',foreground=MUTED)
        self.tree.bind('<Double-1>',lambda e:self.guarded(self.toggle_mod));self.tree.bind('<space>',lambda e:self.guarded(self.toggle_mod))
        actions=tk.Frame(page,bg=PANEL);actions.pack(side='bottom',before=box,fill='x',padx=34,pady=(10,12))
        buttons=[]
        for text,action,width in (('CREATE MOD',self.create_mod,140),('ENABLE / DISABLE',self.toggle_mod,174),('MOVE UP',lambda:self.move_mod(-1),120),('MOVE DOWN',lambda:self.move_mod(1),136),('REFRESH',self.refresh_mods,112),('SAVE LOADOUT',self.save_mods,170)):
            buttons.append(Button(actions,text,lambda f=action:self.guarded(f),width=width,height=42,primary=text=='SAVE LOADOUT'))
        def arrange(event):
            columns=5 if event.width>=800 else 3
            for i in range(len(buttons)):actions.columnconfigure(i,weight=1 if i<columns else 0,uniform='actions' if i<columns else '',minsize=0)
            for i,button in enumerate(buttons):button.grid(row=i//columns,column=i%columns,sticky='ew',padx=(0,8),pady=(0,8))
        actions.bind('<Configure>',arrange)
        label(page,'Restart the game after changing your loadout.',size=SMALL,color=MUTED,wraplength=650,justify='left').pack(side='bottom',before=box,anchor='w',padx=34,pady=(12,0))
        self.redraw_mods()
    def redraw_mods(self,selected=None):
        self.tree.delete(*self.tree.get_children())
        for index,row in enumerate(self.mods):self.tree.insert('','end',iid=str(index),values=(f'{index+1:02d}','ACTIVE' if row['enabled'] else 'STANDBY',row['name']),tags=('on' if row['enabled'] else 'off',))
        if selected is not None:self.tree.selection_set(str(selected));self.tree.see(str(selected))
        self.mod_count.configure(text=f'{sum(bool(r["enabled"]) for r in self.mods):02d} ACTIVE  /  {len(self.mods):02d} INSTALLED')
        if not self.mods:self.status.set('MOD LOADOUT EMPTY / Add mod folders to your installation, then refresh.')
    def mod_index(self):return int(self.tree.selection()[0]) if self.tree.selection() else None
    def toggle_mod(self):
        index=self.mod_index()
        if index is not None:self.mods[index]['enabled']=not self.mods[index]['enabled'];self.redraw_mods(index)
    def move_mod(self,direction):
        index=self.mod_index()
        if index is not None and 0<=index+direction<len(self.mods):self.mods[index],self.mods[index+direction]=self.mods[index+direction],self.mods[index];self.redraw_mods(index+direction)
    def refresh_mods(self):self.mods=self.api.read_mods(self.root);self.redraw_mods()
    def create_mod(self):
        from tkinter import simpledialog
        name=simpledialog.askstring('Create mod','Mod name',parent=self.window)
        if name is None:return
        self.api.create_mod(self.root,name.strip())
        self.refresh_mods()
        self.status.set('MOD CREATED / Enabled for the next launch.')

    def save_mods(self):self.api.save_mods(self.root,self.mods);self.status.set('LOADOUT SAVED / Mod priority applies on next launch.')
    def make_system(self):
        page=self.pages['system'];self.page_heading(page,'SHIP SYSTEMS','MAINTENANCE & UPDATES  /  ALL FILES STAY IN YOUR OPENHW FOLDER')
        area=tk.Frame(page,bg=PANEL);area.pack(fill='both',expand=True,padx=(0,16),pady=(0,16))
        self.system_canvas=tk.Canvas(area,bg=PANEL,highlightthickness=0)
        scrollbar=ttk.Scrollbar(area,orient='vertical',command=self.system_canvas.yview);scrollbar.pack(side='right',fill='y')
        self.system_canvas.configure(yscrollcommand=scrollbar.set);self.system_canvas.pack(side='left',fill='both',expand=True)
        contents=tk.Frame(self.system_canvas,bg=PANEL);inner=self.system_canvas.create_window(0,0,window=contents,anchor='nw')
        contents.bind('<Configure>',lambda e:self.system_canvas.configure(scrollregion=self.system_canvas.bbox('all')))
        self.system_canvas.bind('<Configure>',lambda e:self.system_canvas.itemconfigure(inner,width=e.width))
        cards=[('01','UPDATE CHANNEL','Get the latest official patches in the required order.\nDownloads are verified before installation.','CHECK FOR UPDATES',self.update),
               ('02','SHADER LIBRARY','Back up the local shader cache and rebuild on next launch.\nThe next startup will take longer.','REBUILD CACHE',self.cache),
               ('03','VOICE ARCHIVE','Import a complete localized voice bank from your owned\nHomeworld 1 Classic files. Only matching packs are offered.','IMPORT VOICE PACK',self.import_voice),
               ('04','DIAGNOSTICS','Save your community alias and comment to a private server folder.\nUpload all logs that have not already been uploaded.','REPORT AN ISSUE',self.diagnostics)]
        for number,title,description,action,callback in cards:
            card=tk.Frame(contents,bg=RAISED,padx=20,pady=17);card.pack(fill='x',padx=34,pady=(0,12));card.columnconfigure(1,weight=1)
            label(card,number,size=MONO,color=GOLD,bg=RAISED).grid(row=0,column=0,rowspan=2,sticky='n',padx=(0,16),pady=5)
            label(card,title,size=BOLD,bg=RAISED).grid(row=0,column=1,sticky='w')
            text=label(card,description,size=SMALL,color=MUTED,bg=RAISED,justify='left',wraplength=440);text.grid(row=1,column=1,sticky='w',pady=(5,0))
            card.bind('<Configure>',lambda e,t=text:t.configure(wraplength=max(160,e.width-335)))
            Button(card,action,lambda f=callback:self.guarded(f),width=215,height=44,bg=RAISED).grid(row=0,column=2,rowspan=2,padx=(18,0))
        label(contents,'INSTALLATION / '+str(self.root),size=MONO,color=MUTED,wraplength=800,justify='left').pack(anchor='w',padx=34,pady=8)
    def select_cataclysm_data(self):
        """Use the Windows Explorer folder picker, then validate off the UI thread."""
        if getattr(self,'cata_selecting',False):return
        config=self.api.safe(self.root,'Development/Launcher/cataclysm-directory.txt')
        try:initial=config.read_text(encoding='utf-8').strip()
        except (OSError,UnicodeError):initial=str(Path.home())
        self.cata_selecting=True
        try:
            selected=filedialog.askdirectory(parent=self.window,
                title='Select your Homeworld Cataclysm or Emergence installation',
                initialdir=initial,mustexist=True)
        except Exception:
            self.cata_selecting=False;raise
        if not selected:
            self.cata_selecting=False;return
        self.status.set('CATACLYSM DATA / Checking selected installation...')
        results=queue.Queue()
        def worker():
            try:results.put((True,self.api.cataclysm_directory(selected)))
            except Exception as error:results.put((False,str(error)))
        def poll():
            if not self.window.winfo_exists():return
            try:valid,value=results.get_nowait()
            except queue.Empty:
                self.window.after(50,poll);return
            self.cata_selecting=False
            if not valid:
                self.status.set('CATACLYSM DATA / '+str(value));return
            try:self.api.atomic_write(config,(str(value)+'\n').encode('utf-8'))
            except OSError as error:
                self.status.set('CATACLYSM DATA / Could not save folder: '+str(error));return
            self.status.set('CATACLYSM DATA / '+str(value))
        threading.Thread(target=worker,daemon=True).start()
        self.window.after(50,poll)

    def diagnostics(self):
        import subprocess
        subprocess.Popen([str(self.root/'Launcher.exe'),'--diagnostics-report'],cwd=self.root,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
    def make_footer(self):
        foot=tk.Frame(self.window,bg=BG,height=124);foot.pack(side='bottom',before=self.shell,fill='x',padx=2,pady=(0,2));foot.pack_propagate(False)
        line=tk.Frame(foot,bg=LINE,height=1);line.pack(fill='x')
        label(foot,'SYSTEM STATUS',size=('Share Tech Mono',-10),color=GOLD,bg=BG).place(x=24,y=13)
        status=tk.Label(foot,textvariable=self.status,font=SMALL,fg=INK,bg=BG,anchor='w',justify='left',wraplength=1050)
        status.place(x=24,y=31,relwidth=1,width=-80,height=35)
        self.channel_status=tk.StringVar(value='UPDATE SERVER / Checking for available updates...')
        self.channel_label=label(foot,'',size=SMALL,color=CYAN,bg=BG,textvariable=self.channel_status,wraplength=760)
        self.channel_label.place(x=24,y=72,relwidth=1,width=-300,height=38)
        self.update_now=Button(foot,'UPDATE NOW',lambda:self.guarded(self.update),primary=True,width=220,height=38,bg=BG)
        self.progress=tk.Canvas(foot,height=3,bg=tint('#17313a'),highlightthickness=0);self.progress.pack(side='bottom',fill='x',padx=24,pady=(0,7))
        self.progress.bind('<Configure>',lambda e:self.draw_progress());self.amount=0;self.tick=0
    def draw_progress(self):
        c=self.progress;c.delete('all');w=c.winfo_width()
        if self.busy and self.amount is None:
            x=(self.tick%120)/120*(w+180)-180;c.create_rectangle(x,0,x+180,3,fill=GOLD,outline='')
        elif self.amount:c.create_rectangle(0,0,w*self.amount,3,fill=GOLD,outline='')
    def guarded(self,action):
        try:
            if self.busy:raise self.api.updater.UpdateError('Let the current update finish first.')
            return action()
        except Exception as error:self.dialog('COMMAND INTERRUPTED',str(error))
    def save(self):
        changed={key:variable.get() for key,variable in self.variables.items() if variable.get()!=self.original[key]}
        if changed:self.config.save(changed)
        self.original={key:value.get() for key,value in self.variables.items()};self.status.set('CONFIGURATION SAVED / Changes apply on next launch.')
    def launch(self,diagnostics=False):
        self.save();self.api.save_mods(self.root,self.mods);self.api.start_game(self.root,diagnostics);self.status.set('OPENHW DEPLOYED / '+('Diagnostics enabled.' if diagnostics else 'Have a good flight.'))
    def update(self):
        if self.busy:return
        self.save();self.api.save_mods(self.root,self.mods);self.busy=True;self.amount=None;self.status.set('CONTACTING UPDATE CHANNEL...')
        def worker():
            try:
                command=self.api.prepare_launcher_update(self.root,lambda text,value=None:self.messages.put(('progress',text,value)))
                if command:self.messages.put(('handoff',command,0))
                else:self.messages.put(('done',"You're up to date. OpenHW "+self.api.updater.display_version(self.version)+' / No updates available.',0))
            except Exception as error:self.messages.put(('error',str(error),0))
        threading.Thread(target=worker,daemon=False).start()
    def check_channel(self):
        if not self.busy and not self.channel_fetching:
            self.channel_fetching=True
            def worker():
                try:self.messages.put(('feed','',self.api.updater.fetch_manifest()))
                except Exception as error:self.messages.put(('feed-error',str(error),None))
            threading.Thread(target=worker,daemon=True).start()
        self.window.after(300000,self.check_channel)
    def receive_channel(self,feed):
        self.channel_fetching=False
        try:
            self.api.updater.update_plan(feed, self.version)
        except self.api.updater.FreshInstallRequired:
            self.channel_status.set('NEW INSTALLATION REQUIRED / This is the old '+self.version+' folder. Install the 1.1 base separately, then update there.')
            import webbrowser
            self.update_now.configure(text='GET NEW INSTALLER', command=lambda: webbrowser.open('https://openhw.tech/#/download'))
            self.update_now.place(relx=1,x=-244,y=72,width=220,height=38)
            return
        except self.api.updater.UpdateError as error:
            self.channel_status.set('UPDATE PATH UNAVAILABLE / '+str(error))
            self.update_now.place_forget()
            return
        self.update_now.configure(text='UPDATE NOW', command=self.update)
        game_new=self.api.updater.compare_versions(feed['latest'],self.version)>0
        component=feed.get('launcher')
        launcher_new=component and self.api.updater.compare_versions(component['version'],self.api.VERSION)>0
        if game_new or launcher_new:
            self.channel_status.set('UPDATE AVAILABLE / OpenHW '+self.api.updater.display_version(feed['latest'])+' - ready to download and install.')
            self.update_now.place(relx=1,x=-244,y=72,width=220,height=38)
        else:
            self.channel_status.set("YOU'RE UP TO DATE / OpenHW "+self.api.updater.display_version(self.version))
            self.update_now.place_forget()
    def cache(self):
        if self.dialog('REBUILD SHADER LIBRARY','Back up the current local cache? OpenHW will rebuild it at the next startup.',confirm=True):self.status.set(self.api.rebuild_shader_cache(self.root))
    def import_voice(self):
        self.api.updater.stop_if_game_running()
        folder=filedialog.askdirectory(parent=self.window,title='Select your localized Homeworld 1 Classic Data folder')
        if not folder:return
        language=self.dialog('VOICE ARCHIVE','Choose the actual language of this owned voice bank.',choices=self.api.LANGUAGES[1:])
        if not language:return
        selected=self.api.launcher_languages.import_classic(self.root,folder,language)
        control,display,options=self.choices['voiceLanguage'];options.clear();options.update(self.api.launcher_languages.available(self.root))
        control.configure(values=list(options.values()));self.variables['voiceLanguage'].set(str(selected));display.set(options[str(selected)])
        self.status.set('VOICE ARCHIVE IMPORTED / Save configuration to select it.')
    def poll(self):
        self.tick+=3
        try:
            while True:
                try:kind,text,value=self.messages.get_nowait()
                except queue.Empty:break
                if kind=='feed':self.receive_channel(value);continue
                if kind=='feed-error':
                    self.channel_fetching=False;self.channel_status.set('UPDATE SERVER / Temporarily unavailable; retrying automatically.');continue
                if kind=='handoff':
                    self.api.start_update_handoff(self.root,text);self.window.destroy();return
                if kind=='collection':
                    self.responses.put(filedialog.askdirectory(parent=self.window,title='Select Homeworld Remastered Collection'));continue
                self.status.set(text);self.amount=value
                if kind!='progress':self.finish_update(kind,text,value)
            self.draw_progress()
        except Exception as error:
            self.busy=False;self.amount=0
            self.status.set('UPDATE INTERRUPTED / '+str(error)+'. You can retry or close the Launcher.')
        finally:
            try:
                if self.window.winfo_exists():self.window.after(100,self.poll)
            except tk.TclError:pass
    def finish_update(self,kind,text,value):
        # Network errors belong in the status area. A borderless modal error
        # window can end up behind its parent and trap all input in a grab.
        self.busy=False;self.amount=value if kind=='done' else 0
        if kind=='done':
            # A check with no handoff did not change any installed files.
            # Complete it without rebuilding the UI or reading files here.
            self.channel_status.set("YOU'RE UP TO DATE / OpenHW "+self.api.updater.display_version(self.version))
            self.update_now.place_forget()
        elif kind=='error':
            self.status.set('UPDATE CHECK FAILED / '+text+'. You can retry or close the Launcher.')
    def popup(self,title,width=560,height=300):
        win=tk.Toplevel(self.window);win.withdraw();win.configure(bg=LINE);win.transient(self.window)
        result={'value':None}
        def finish(value=None):result['value']=value;win.destroy()
        win.chrome=Chrome(win,finish,title=title,height=52)
        content=tk.Frame(win,bg=PANEL,padx=24,pady=20);content.pack(fill='both',expand=True,padx=2,pady=(0,2))
        x=self.window.winfo_x()+(self.window.winfo_width()-width)//2;y=self.window.winfo_y()+(self.window.winfo_height()-height)//2
        win.geometry(f'{width}x{height}+{x}+{y}');self.modal=win
        return win,content,result,finish
    def show_popup(self,win):
        if self.preview:
            win.attributes('-alpha',0.0)
            user=ctypes.windll.user32;get=user.GetWindowLongPtrW;put=user.SetWindowLongPtrW
            get.argtypes=[wintypes.HWND,ctypes.c_int];get.restype=ctypes.c_ssize_t
            put.argtypes=[wintypes.HWND,ctypes.c_int,ctypes.c_ssize_t];put.restype=ctypes.c_ssize_t
            hwnd=win.chrome.hwnd();put(hwnd,-20,(get(hwnd,-20)|0x080000a0)&~0x40000)
        win.deiconify()
        if not self.preview:win.grab_set();win.focus_force()
        win.wait_window();self.modal=None
    def dialog(self,title,text,*,confirm=False,choices=None):
        win,content,result,finish=self.popup(title,height=320 if choices else 280)
        label(content,text,size=BODY,wraplength=500,justify='left').pack(fill='x',pady=(2,20))
        selected=None
        if choices:
            selected=tk.StringVar(value=choices[0]);ttk.Combobox(content,textvariable=selected,values=choices,state='readonly',font=BODY).pack(fill='x',pady=(0,20))
        actions=tk.Frame(content,bg=PANEL);actions.pack(side='bottom',fill='x')
        Button(actions,'CONFIRM' if confirm or choices else 'UNDERSTOOD',lambda:finish(selected.get() if selected else True),primary=True,width=220).pack(side='right')
        if confirm or choices:Button(actions,'CANCEL',lambda:finish(False),width=155).pack(side='left')
        win.bind('<Return>',lambda e:finish(selected.get() if selected else True));self.show_popup(win)
        return result['value']
    def pick_color(self,initial):
        win,content,result,finish=self.popup('PALETTE / CUSTOM COLOR',width=520,height=400)
        values=[tk.IntVar(value=int(initial[i:i+2],16)) for i in (1,3,5)];hexcode=tk.StringVar(value=initial.upper())
        swatch=tk.Canvas(content,height=68,bg=initial,highlightthickness=1,highlightbackground=LINE);swatch.pack(fill='x',pady=(0,18))
        sliders=[]
        def repaint(*args):
            color='#' + ''.join(f'{v.get():02x}' for v in values);hexcode.set(color.upper());swatch.configure(bg=color)
            for i,slider in enumerate(sliders):
                slider.delete('all');slider.create_text(0,18,text=('RED','GREEN','BLUE')[i],font=MONO,fill=MUTED,anchor='w')
                slider.create_rectangle(72,12,378,24,fill=tint('#233f49'),outline='');x=72+306*values[i].get()/255
                slider.create_rectangle(72,12,x,24,fill=(GOLD,CYAN,tint('#8fb2e0'))[i],outline='');slider.create_line(x,6,x,30,fill=INK,width=2)
                slider.create_text(448,18,text=f'{values[i].get():03d}',font=MONO,fill=INK,anchor='e')
        for i,v in enumerate(values):
            slider=tk.Canvas(content,height=36,bg=PANEL,highlightthickness=0,cursor='hand2');slider.pack(fill='x');sliders.append(slider)
            def set_value(event,index=i):values[index].set(round(max(0,min(1,(event.x-72)/306))*255));repaint()
            slider.bind('<Button-1>',set_value);slider.bind('<B1-Motion>',set_value)
        actions=tk.Frame(content,bg=PANEL);actions.pack(fill='x',pady=(18,0))
        self.entry(actions,hexcode,width=10).pack(side='left')
        def apply():
            value=hexcode.get().strip().lstrip('#')
            if len(value)==6:
                try:int(value,16)
                except ValueError:return
                finish('#'+value)
        Button(actions,'APPLY COLOR',apply,width=210,primary=True).pack(side='right')
        repaint();win.bind('<Return>',lambda e:apply());self.show_popup(win)
        return result['value']
    def close(self):
        if self.busy:self.dialog('UPDATE IN PROGRESS','Let the update finish before closing the launcher.');return
        dirty=any(value.get()!=self.original[key] for key,value in self.variables.items()) or self.mods!=self.api.read_mods(self.root)
        if dirty and not self.dialog('UNSAVED CONFIGURATION','Close without saving your settings and mod loadout?',confirm=True):return
        self.window.destroy()

def run(root,*,select_cataclysm=False):
    import openhw_launcher as backend
    app=App(root,backend)
    if select_cataclysm:app.window.after(150,lambda:app.guarded(app.select_cataclysm_data))
    app.window.mainloop()

def wait_for_launcher_exit(process_ids, timeout=60):
    """Wait on handles, never terminate a game or another user process."""
    if os.name != 'nt':return
    import time
    kernel=ctypes.WinDLL('kernel32',use_last_error=True)
    kernel.OpenProcess.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD];kernel.OpenProcess.restype=wintypes.HANDLE
    kernel.WaitForSingleObject.argtypes=[wintypes.HANDLE,wintypes.DWORD];kernel.WaitForSingleObject.restype=wintypes.DWORD
    kernel.CloseHandle.argtypes=[wintypes.HANDLE]
    deadline=time.monotonic()+timeout
    for identity in process_ids:
        if not identity:continue
        if identity==os.getpid():raise RuntimeError('Invalid update handoff process')
        handle=kernel.OpenProcess(0x00100000,False,identity)
        if not handle:
            if ctypes.get_last_error()==87:continue
            raise RuntimeError('Cannot confirm the old Launcher has closed')
        try:
            remaining=max(0,int((deadline-time.monotonic())*1000))
            if kernel.WaitForSingleObject(handle,remaining)!=0:
                raise RuntimeError('The old Launcher is still closing. Retry the update shortly.')
        finally:kernel.CloseHandle(handle)


def update_result_kind(result):
    # These results hand ownership to another process. Reopening Launcher here
    # would race that process while it replaces Launcher or installs the game.
    return 'restart' if result in ('restart','full-install') else 'done'


def run_update(root, process_ids=(), manifest=None):
    """Launcher-styled automatic handoff; no manual external-updater step."""
    import subprocess
    import openhw_updater as updater
    root=Path(root).resolve();load_fonts(utility_font_folder(root))
    set_palette(read_theme(root/THEME_FILE))
    window=tk.Tk();window.withdraw();window.configure(bg=LINE);window.title('OpenHW / Updating')
    messages=queue.Queue();responses=queue.Queue();cancel=threading.Event();busy=False
    status=tk.StringVar(value='Preparing your update...');amount=[None];tick=[0]
    def reopen():
        subprocess.Popen([str(root/'Launcher.exe')],cwd=root,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        window.destroy()
    def close():
        if busy:cancel.set();status.set('Stopping after the current safe step...')
        else:reopen()
    chrome=Chrome(window,close,title='OPENHW / FLEET SYSTEMS UPDATE')
    body=tk.Frame(window,bg=PANEL,padx=30,pady=24);body.pack(fill='both',expand=True,padx=2,pady=(0,2))
    label(body,'KEEPING THE FLEET READY',size=HEADING,color=GOLD).pack(anchor='w')
    label(body,'Updates are verified before installation. Your settings and saves are kept.',size=SMALL,color=MUTED).pack(anchor='w',pady=(8,20))
    label(body,'',textvariable=status,size=BODY,wraplength=680,justify='left').pack(fill='x',pady=10)
    bar=tk.Canvas(body,height=6,bg=BG,highlightthickness=0);bar.pack(fill='x',pady=16)
    buttons=tk.Frame(body,bg=PANEL);buttons.pack(side='bottom',fill='x')
    retry=Button(buttons,'RETRY UPDATE',lambda:start(),primary=True,width=240)
    back=Button(buttons,'RETURN TO LAUNCHER',close,width=250);back.pack(side='right')
    logdir=updater.inside(root,'Development/Logs');logdir.mkdir(parents=True,exist_ok=True)
    def progress(text,value=None):messages.put(('progress',text,value))
    def start():
        nonlocal busy
        if busy:return
        busy=True;cancel.clear();retry.pack_forget();status.set('Preparing the automatic update handoff...')
        def worker():
            with (logdir/'launcher-update.log').open('a',encoding='utf-8',buffering=1) as log:
                def record(text,value=None):log.write(text+'\n');progress(text,value)
                try:
                    wait_for_launcher_exit(process_ids)
                    version=updater.update(root,record,cancel.is_set,
                        lambda:(messages.put(('collection','',None)),responses.get())[1],manifest=manifest)
                    messages.put((update_result_kind(version),version,1))
                except Exception as error:
                    import traceback
                    traceback.print_exc(file=log);messages.put(('error',str(error),0))
        threading.Thread(target=worker,daemon=False).start()
    def poll():
        nonlocal busy
        try:
            while True:
                kind,text,value=messages.get_nowait()
                if kind=='collection':responses.put(filedialog.askdirectory(parent=window,title='Select your owned Homeworld Remastered Collection'));continue
                if kind=='done':busy=False;reopen();return
                if kind=='restart':window.destroy();return
                status.set(text);amount[0]=value
                if kind=='error':busy=False;retry.pack(side='left')
        except queue.Empty:pass
        bar.delete('all');width=bar.winfo_width();tick[0]+=8
        if busy and amount[0] is None:
            x=tick[0]%(width+120)-120;bar.create_rectangle(x,0,x+120,6,fill=GOLD,outline='')
        elif amount[0]:bar.create_rectangle(0,0,width*amount[0],6,fill=GOLD,outline='')
        window.after(100,poll)
    window.geometry(f'780x370+{max(0,(window.winfo_screenwidth()-780)//2)}+{max(0,(window.winfo_screenheight()-370)//2)}')
    window.deiconify();window.update_idletasks();chrome.taskbar();window.lift();window.after(100,poll);window.after(200,start);window.mainloop()
