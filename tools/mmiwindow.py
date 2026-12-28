# the Audi MMI in a browser page: mmiwindow.py <work folder> <port> <command that starts the emulator> (see emu-audi.sh)
# starts the emulator, draws what the HMI sends while it runs, and passes buttons on. Answers only on 127.0.0.1.
import sys,os,re,time,subprocess,threading,signal
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from urllib.parse import urlparse,parse_qs
import hwgdraw
from hwgtape import records
here=os.path.dirname(os.path.abspath(__file__)); work=sys.argv[1]; port=int(sys.argv[2])
cv=threading.Condition(); typing=threading.Lock(); frame=[0,b'']
def read():
    g=hwgdraw.Gpu(); k=0
    for t,s,b in records(fifo):
        try:
            if t==46:
                p=os.path.join(work,'live.png'); hwgdraw.png(p,g.scr); k+=1
                with cv: frame[0]=k; frame[1]=open(p,'rb').read(); cv.notify_all()
            else: g.feed(t,s,b)
        except Exception as e: print('draw:',repr(e),flush=True)
class H(BaseHTTPRequestHandler):
    timeout=10
    def log_message(*a): pass
    def out(s,c,b=b'',ty='text/plain',**x):
        s.send_response(c); s.send_header('Content-Type',ty); s.send_header('Content-Length',str(len(b))); s.send_header('Cache-Control','no-store'); s.send_header('Content-Security-Policy',"frame-ancestors 'none'")
        for k,v in x.items(): s.send_header(k.replace('_','-'),str(v))
        s.end_headers(); s.wfile.write(b)
    def ok(s): return s.headers.get('Host') in[h+p for h in('127.0.0.1','localhost') for p in([f':{port}','']if port==80 else[f':{port}'])]
    def do_GET(s):
        u=urlparse(s.path)
        if not s.ok(): return s.out(403)
        if u.path=='/': return s.out(200,open(os.path.join(here,'mmi.html'),'rb').read(),'text/html; charset=utf-8')
        if u.path!='/frame': return s.out(404)
        try: a=int(parse_qs(u.query).get('after',['-1'])[0])
        except ValueError: return s.out(400)
        with cv:
            if frame[0]<=a or not frame[0]: cv.wait(2)
            n,b=frame
        st=('stopped' if emu.poll() is not None else 'running' if n else 'starting, about 15 s' if time.time()-t0<120 else 'no picture yet: see audi.txt in the work folder')+f' - frame {n}'
        if n==a or not n: return s.out(204,X_Frame=n or -1,X_State=st)
        s.out(200,b,'image/png',X_Frame=n,X_State=st)
    def do_POST(s):
        if not s.ok() or s.headers.get('X-MMI')!='1' or s.path!='/cmd': return s.out(403)
        n=s.headers.get('Content-Length',''); c=s.rfile.read(int(n)) if re.fullmatch('[0-9]{1,2}',n) else b''
        if not re.fullmatch(rb'key [0-9]{1,3}(@[0-9]{1,2})?( [0-9])?|turn -?[0-9]{1,2}',c): return s.out(400)
        if not frame[0]: return s.out(409)   # not started yet
        try:
            with typing: os.write(emu.stdin.fileno(),c+b'\n')   # does not wait: the pipe is non-blocking
            s.out(200)
        except BlockingIOError: s.out(503)
        except OSError: s.out(410)
emu=None
def end(*a):
    if not emu: os._exit(1)
    for g in signal.SIGTERM,signal.SIGKILL:
        try: os.killpg(emu.pid,g); emu.wait(3)
        except (OSError,subprocess.TimeoutExpired): pass
    os.path.exists(fifo) and os.unlink(fifo)
    os._exit(0)
web=ThreadingHTTPServer(('127.0.0.1',port),H)   # first: a second window with the same port ends here
stop={signal.SIGTERM,signal.SIGINT,signal.SIGHUP}; [signal.signal(x,end) for x in stop]; signal.pthread_sigmask(signal.SIG_BLOCK,stop)   # until there is something to end
t0=time.time(); fifo=os.path.join(work,'live.av'); os.path.exists(fifo) and os.unlink(fifo); os.mkfifo(fifo)
log=open(os.path.join(work,'audi.txt'),'wb'); emu=subprocess.Popen(sys.argv[3:],stdin=subprocess.PIPE,stdout=log,stderr=log,env=dict(os.environ,AV=fifo),start_new_session=True,preexec_fn=lambda:signal.pthread_sigmask(signal.SIG_UNBLOCK,stop))
os.set_blocking(emu.stdin.fileno(),False); signal.pthread_sigmask(signal.SIG_UNBLOCK,stop)
threading.Thread(target=read,daemon=True).start(); print(f'http://127.0.0.1:{port}',flush=True)
web.serve_forever()
