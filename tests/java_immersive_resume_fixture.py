#!/usr/bin/env python3
"""Exercise the actual generated Activity's fullscreen scheduling without Android UI."""
from pathlib import Path
import sys
activity=Path(sys.argv[1]).read_text()
out=Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
start=activity.index('    public void setFullScreenOnUiThread(boolean fullScreen)')
end=activity.index('    private void trySetFullScreen(boolean fullScreen)',start)
methods=activity[start:end]
# Pen dispatch is covered separately; keep this fixture scoped to fullscreen.
pen_start=methods.find('    private StudioPenActivity studioPenActivity;')
if pen_start>=0:
    pen_end=methods.index('    private final Runnable studioRestoreFullscreen',pen_start)
    methods=methods[:pen_start]+methods[pen_end:]

code=r'''
import java.util.*;
class BaseActivity {public void onResume(){}public void onWindowFocusChanged(boolean focus){}}
class android {static class view {static class View {
    static class Job {Runnable fn;long time;Job(Runnable f,long t){fn=f;time=t;}}
    long now;List<Job> jobs=new ArrayList<>();
    void removeCallbacks(Runnable fn){jobs.removeIf(j->j.fn==fn);}
    void post(Runnable fn){postDelayed(fn,0);}
    void postDelayed(Runnable fn,long delay){jobs.add(new Job(fn,now+delay));}
    void advance(long ms){long until=now+ms;while(true){Job next=null;for(Job j:jobs)if(j.time<=until&&(next==null||j.time<next.time))next=j;if(next==null)break;jobs.remove(next);now=next.time;next.fn.run();}now=until;}
}}}
public class StudioImmersiveResumeTest extends BaseActivity {
    static class Window {android.view.View decor=new android.view.View();android.view.View getDecorView(){return decor;}}
    Window window=new Window();boolean focused=true,finishing=false,barsVisible=true,inFullScreen=false;int restores,cancels;
    Window getWindow(){return window;}boolean hasWindowFocus(){return focused;}boolean isFinishing(){return finishing;}
    void runOnUiThread(Runnable fn){fn.run();}
    void cancelStudioVolume(){++cancels;}
    void trySetFullScreen(boolean fullscreen){if(!fullscreen)throw new AssertionError("non-fullscreen restore");barsVisible=false;inFullScreen=true;++restores;}
    /* PRODUCTION */
    static void check(boolean ok,String why){if(!ok)throw new AssertionError(why);}
    public static void main(String[] args){
        StudioImmersiveResumeTest t=new StudioImmersiveResumeTest();android.view.View decor=t.window.decor;
        t.onResume();decor.advance(0);check(!t.barsVisible && t.restores==1,"resume failed with false cached flag");
        t.barsVisible=true;decor.advance(250);check(!t.barsVisible && t.restores==2,"late Qt flags not corrected");
        t.barsVisible=true;t.onWindowFocusChanged(true);decor.advance(0);check(!t.barsVisible,"focus return kept bars visible");
        t.focused=false;t.onWindowFocusChanged(false);decor.advance(250);check(t.cancels==1 && t.restores==3,"background callbacks changed window or left tool held");
        t.focused=true;t.barsVisible=true;t.setFullScreenOnUiThread(false);decor.advance(0);check(!t.barsVisible,"Qt resume flag disabled immersive policy");
        decor.advance(250);check(decor.jobs.isEmpty(),"fullscreen restore loops continuously");
        t.finishing=true;int before=t.restores;t.onResume();decor.advance(500);check(before==t.restores,"finishing activity restored flags");
        System.out.println("PASS: immersive resume, stale cached flags, late Qt changes, focus/pause safety and bounded retries");
    }
}
'''
(out/'StudioImmersiveResumeTest.java').write_text(code.replace('    /* PRODUCTION */',methods))