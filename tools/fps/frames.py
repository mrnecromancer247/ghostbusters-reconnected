# per-frame dt sampled from the engine: CGameBase dt float at 0x84476730 and ticks 0x844735A4
import sys,os,time; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from gmem import *
for i in range(5):
    print('dt',rf(0x84476730),'ticks',r32(0x844735A4),'frametime(flip)',rf(0x845DE0CC)); time.sleep(0.2)
