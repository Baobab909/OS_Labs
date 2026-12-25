"""Полная партия через реальные процессы. Сервер на порту 35555 должен быть остановлен."""
from pathlib import Path
import tempfile, subprocess, os, select

os.environ.setdefault("KP_PORT", "35555")
build = Path(__file__).resolve().parent / 'build'
processes = []
def start(name):
    p = subprocess.Popen([build/name], cwd=tmp, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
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
    assert 'запущен' in read(s,'\n')
    return s

with tempfile.TemporaryDirectory() as tmp:
    try:
        s = server()
        a,b = start('client'),start('client')
        for p,name in [(a,'Rita'),(b,'Sasha')]:
            assert 'Привет' in send(p,name)
        assert 'создана' in send(a,'create sea')
        own = send(b,'join sea')
        assert 'Ваш ход' in read(a)
        assert 'Сейчас ход' in send(b,'A1')
        assert 'Введите' in send(a,'Z9')
        # Координаты берём с собственного поля второго клиента.
        targets = []
        for row in own.splitlines():
            cols = row.split()
            if cols and cols[0].isdigit():
                for x,val in enumerate(cols[1:11]):
                    if val=='#': targets.append(chr(65+x)+cols[0])
        assert len(targets)==20
        for coord in targets[:-1]:
            assert 'Ваш ход' in send(a,coord)
            read(b)
        assert 'Уже' in send(a,targets[0])
        a.stdin.write((targets[-1]+'\n').encode())
        a.stdin.flush()
        for p,word in [(a,'Победа'),(b,'Поражение')]:
            msg=read(p)
            if word not in msg: msg+=read(p)
            assert word in msg
        assert 'Поражений: 1' in send(b,'stats')
        for p in [a,b,s]:
            p.terminate()
            p.wait()
        server()
        c=start('client')
        send(c,'Rita')
        assert 'Побед: 1' in send(c,'stats')
        print('OK: 20 hits, victory, defeat, invalid and duplicate shots, stats after restart')
    finally:
        for p in processes:
            if p.poll() is None: p.terminate()
            p.wait()
