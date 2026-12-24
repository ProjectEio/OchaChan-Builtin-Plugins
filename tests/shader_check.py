"""Execute the production GLES shader pair with Android SDK SwiftShader on Windows."""
import ctypes as c
import re
import sys
from pathlib import Path

from android_scenarios import SDK

P, Int, U, F, S = c.c_void_p, c.c_int, c.c_uint, c.c_float, c.c_char_p
folder = Path(sys.argv[1]) if len(sys.argv) > 1 else SDK / "emulator/lib64/gles_swiftshader"
folder = folder.resolve()
egl = c.WinDLL(str(folder / "libEGL.dll"))
gl = c.WinDLL(str(folder / "libGLESv2.dll"))

def fn(name, ret, *params):
    proc = getattr(egl if name.startswith("egl") else gl, name)
    proc.argtypes = params
    proc.restype = ret
    return proc

def ints(*values):
    return (Int * len(values))(*values)

display = fn("eglGetDisplay", P, P)(None)
assert display and fn("eglInitialize", U, P, P, P)(display, None, None)
cfg, count = P(), Int()
prefs = ints(0x3033, 1, 0x3040, 0x0040, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3038)
assert fn("eglChooseConfig", U, P,P,P,Int,P)(display, prefs, c.byref(cfg), 1, c.byref(count))
assert count.value
ctx = fn("eglCreateContext", P, P,P,P,P)(display, cfg, None, ints(0x3098, 3, 0x3038))
surf = fn("eglCreatePbufferSurface", P, P,P,P)(display, cfg, ints(0x3057, 32, 0x3056, 32, 0x3038))
current = fn("eglMakeCurrent", U, P,P,P,P)
assert ctx and surf and current(display, surf, surf, ctx)
print(fn("glGetString", S, U)(0x1f02).decode())
source = (Path(__file__).resolve().parents[1] / "plugins/shared/runtime/gpu_renderer.hpp").read_text(encoding="utf-8")
program = fn("glCreateProgram", U)()
for kind, label in [(0x8b31, "Vert"),(0x8b30,"Frag")]:
    text = re.search('k'+label+r' = R"\((.*?)\)";', source, re.DOTALL)[1]
    shader = fn("glCreateShader", U, U)(kind)
    fn("glShaderSource",None,U,Int,P,P)(shader, 1, c.byref(S(text.encode())), None)
    fn("glCompileShader", None,U)(shader)
    status = Int()
    fn("glGetShaderiv",None,U,U,P)(shader,0x8b81,c.byref(status))
    if not status.value:
        error=c.create_string_buffer(4096)
        fn("glGetShaderInfoLog",None,U,Int,P,P)(shader,4096,None,error)
        raise RuntimeError(error.value)
    fn("glAttachShader",None,U,U)(program,shader)
fn("glLinkProgram",None,U)(program)
fn("glGetProgramiv",None,U,U,P)(program,0x8b82,c.byref(status))
assert status.value
fn("glUseProgram",None,U)(program)
fn("glViewport",None,Int,Int,Int,Int)(0,0,32,32)
verts = (F*16)(0,0,0,0,1,0,1,0,0,1,0,1,1,1,1,1)
buf=U()
fn("glGenBuffers",None,Int,P)(1,c.byref(buf))
fn("glBindBuffer",None,U,U)(0x8892,buf)
fn("glBufferData",None,U,c.c_ssize_t,P,U)(0x8892,c.sizeof(verts),verts,0x88e4)
for n in range(2):
    fn("glEnableVertexAttribArray",None,U)(n)
    fn("glVertexAttribPointer",None,U,Int,U,U,Int,P)(n,2,0x1406,0,16,n*8)
tex=U()
fn("glGenTextures",None,Int,P)(1,c.byref(tex))
fn("glBindTexture",None,U,U)(0x0de1,tex)
fn("glTexParameteri",None,U,U,Int)(0x0de1,0x2801,0x2600)
fn("glTexImage2D",None,U,Int,Int,Int,Int,Int,U,U,P)(0x0de1,0,0x1908,1,1,0,0x1908,0x1401,(c.c_ubyte*4)(255,0,0,255))

def uniform(name,*values):
    loc=fn("glGetUniformLocation",Int,U,S)(program,name.encode())
    assert loc>=0
    fn(f"glUniform{len(values)}f",None,Int,*([F]*len(values)))(loc,*values)

def render(x=16,y=16):
    fn("glClear",None,U)(0x4000)
    fn("glDrawArrays",None,U,Int,Int)(5,0,4)
    pixel=(c.c_ubyte*4)()
    fn("glReadPixels",None,Int,Int,Int,Int,U,U,P)(x,y,1,1,0x1908,0x1401,pixel)
    assert fn("glGetError",U)()==0
    return list(pixel)[:3]

uniform("uView",32,32)
uniform("uRect",4,12,24,8)
uniform("uTint",1,1,1,1)
uniform("uTransform",1,0,0)
uniform("uAdjust",1,1,1)
assert render(6,16)==[255,0,0] and render(16,6)==[0,0,0]
uniform("uTransform",0,1,0)
assert render(6,16)==[0,0,0] and render(16,6)==[255,0,0]
uniform("uTint",1,1,1,.5)
assert render()[0] in (127,128)
uniform("uTint",1,1,1,1)
uniform("uAdjust",1,1,0)
assert all(53 <= v <= 55 for v in render())
uniform("uAdjust",.5,1,1)
assert render()[0] in (127,128)
uniform("uAdjust",1,0,1)
assert all(v in (127,128) for v in render())
assert current(display,None,None,None)
fn("eglDestroySurface",U,P,P)(display,surf)
fn("eglDestroyContext",U,P,P)(display,ctx)
fn("eglTerminate",U,P)(display)
print("GLES pixel checks passed: placement, rotation, alpha, saturation, brightness, contrast")

