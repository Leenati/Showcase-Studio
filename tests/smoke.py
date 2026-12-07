"""Exercise the exact command builder using synthetic images; no game/GPU required."""
import json, pathlib, subprocess, sys, tempfile
build = pathlib.Path(sys.argv[1]).resolve()
suffix = '.exe' if sys.platform == 'win32' else ''
exe = build / ('test-args'+suffix)
core = build / ('core-tests'+suffix)
for mode, w, h, fps, n in [('preview',1920,1080,60,8), ('4k',3840,2160,120,8), ('lossless',1920,1080,60,8)]:
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([str(core)],cwd=d,check=True,stdout=subprocess.DEVNULL)
        args=subprocess.check_output([str(exe),mode],text=True).splitlines()
        p=subprocess.Popen(['ffmpeg','-threads','2',*args[:-1],'-threads','2',args[-1]],cwd=d,stdin=subprocess.PIPE)
        # Bottom-up red/blue frame; output is flipped by the actual command builder.
        frame=bytes([255,0,0,255])*w*(h//2)+bytes([0,0,255,255])*w*(h//2)
        try:
            for i in range(n): p.stdin.write(frame)
            p.stdin.close()
            assert p.wait(timeout=60)==0
        finally:
            if p.poll() is None: p.kill()
        merge='merge-lossless' if mode=='lossless' else 'merge'
        a=subprocess.check_output([str(exe),merge],text=True).splitlines()
        subprocess.run(['ffmpeg',*a],cwd=d,check=True,timeout=60)
        data=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_streams','-of','json',a[-1]],cwd=d))
        v,au=data['streams'];assert (v['width'],v['height'])==(w,h)
        assert v['avg_frame_rate']==f'{fps}/1' and au['codec_type']=='audio'
        print(mode, w,h,fps,v['codec_name'],au['codec_name'],'PASS',flush=True)
