"""Полная партия через реальные процессы. Сервер на порту 35798 должен быть остановлен."""
from pathlib import Path
import tempfile, subprocess, os, select

os.environ.setdefault("KP_PORT", "35798")
build = Path(__file__).resolve().parent / 'build'
processes = []
def start(name):
    p = subprocess.Popen([build/name], cwd=tmp, stdin=subprocess.PIPE, stdout=subprocess.PIPE if name!="server" else subprocess.DEVNULL)
    processes.append(p)
    return p

def read(p, end='> '):
    data = b''
    while not data.endswith(end.encode()):
        assert select.select([p.stdout], [], [], 4)[0], data.decode()
        part = os.read(p.stdout.fileno(), 8192)
        assert part
        data += part
    return data.decode()

def send(p, text):
    p.stdin.write((text+'\n').encode())
    p.stdin.flush()
    return read(p)

def server():
    s = start('server')
    import time; time.sleep(0.12)
    return s

def run(a,b,mode):
    assert 'создана' in send(a,'create sea')
    initial=send(b,'join sea')
    read(a)
    coords=[x+str(y) for y in range(1,11) for x in 'ABCDEFGHIJ']
    if mode=='control':
        coords=[chr(65+i)+row[0] for line in initial.splitlines()
                if (row:=line.split()) and row[0].isdigit()
                for i,c in enumerate(row[1:11]) if c=='#']
        assert len(coords)==20
    clients=[a,b]
    turn=0
    steps=[0,0]
    misses=sunk=0
    while True:
        pos=coords[steps[turn]]
        steps[turn]+=1
        msg=send(clients[turn],pos)
        other=read(clients[1-turn])
        if 'Потоплен' in msg: sunk+=1
        if 'Игра завершена' in msg:
            if 'Победа' not in msg: msg+=read(clients[turn])
            if 'Поражение' not in other: other+=read(clients[1-turn])
            assert 'Победа' in msg and 'Поражение' in other
            return sum(steps),misses,sunk,turn
        if 'Мимо' in msg:
            misses+=1
            turn=1-turn
            assert 'Ваш ход' in other
        else: assert 'Ваш ход' in msg

with tempfile.TemporaryDirectory() as tmp:
    try:
        server()
        a,b=start('client'),start('client')
        send(a,'Rita')
        send(b,'Sasha')
        print('mode,game,shots,misses,sunk,winner')
        for mode in ['control','scan']:
            for j in range(10):
                print(mode,j+1,*run(a,b,mode),sep=',',flush=True)
        print(send(a,'stats'),send(b,'stats'))
    finally:
        for p in processes:
            p.terminate()
            p.wait()
