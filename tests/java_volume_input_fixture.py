#!/usr/bin/env python3
"""Compile/run the production Android volume state machine with a deterministic UI clock."""
from pathlib import Path
import sys
source=Path(__file__).resolve().parents[1]/'mobile_core/studio_volume_input.java.inc'
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
harness=r'''
import java.util.*;
public class StudioVolumeInputTest {
    static class Looper {static Looper getMainLooper(){return new Looper();}}
    static class Handler {
        static long now;
        static class Job {Runnable fn;long when;Job(Runnable f,long t){fn=f;when=t;}}
        static List<Job> jobs=new ArrayList<>();
        Handler(Looper ignored){}
        void removeCallbacks(Runnable fn){jobs.removeIf(j->j.fn==fn);}
        void postDelayed(Runnable fn,long delay){jobs.add(new Job(fn,now+delay));}
        static void advance(long amount){long until=now+amount;while(true){Job next=null;for(Job j:jobs)if(j.when<=until&&(next==null||j.when<next.when))next=j;if(next==null)break;jobs.remove(next);now=next.when;next.fn.run();}now=until;}
    }
    static class KeyEvent {
        static final int KEYCODE_VOLUME_DOWN=25,KEYCODE_VOLUME_UP=24;
        long time;int repeats;boolean canceled;
        KeyEvent(){time=Handler.now;}
        long getEventTime(){return time;}int getRepeatCount(){return repeats;}boolean isCanceled(){return canceled;}
    }
    static class JNIWrappers {
        static boolean enabled=true;static int upHold=9,downHold=10;
        static List<Integer> actions=new ArrayList<>();
        static boolean volumeMappingEnabled(){return enabled;}
        static int volumeLongPressMs(){return 175;}
        static int volumeKeyAction(boolean up,boolean hold){return hold?(up?upHold:downHold):(up?2:1);}
        static void volumeExecute(int action){actions.add(action);}
    }
    boolean haveLibsLoaded=true;
    /* PRODUCTION */
    static void check(boolean ok,String label){if(!ok)throw new AssertionError(label+" "+JNIWrappers.actions);}
    static void expect(Integer... expected){check(JNIWrappers.actions.equals(Arrays.asList(expected)),"action sequence");JNIWrappers.actions.clear();}
    void down(int key){check(studioVolumeDown(key,new KeyEvent()),"down consumed");}
    void up(int key){check(studioVolumeUp(key,new KeyEvent()),"up consumed");}
    public static void main(String[] args){
        StudioVolumeInputTest t=new StudioVolumeInputTest();int down=25,up=24;
        t.down(down);Handler.advance(80);t.up(down);expect(1);
        t.down(up);Handler.advance(80);t.up(up);expect(2);
        t.down(up);Handler.advance(200);check(JNIWrappers.actions.equals(Arrays.asList(9)),"regular picker begins before release");
        Handler.advance(500);check(JNIWrappers.actions.size()==1,"temporary picker repeated");t.up(up);expect(9,-1);
        t.down(down);Handler.advance(200);t.cancelStudioVolume();Handler.advance(1000);t.up(down);expect(10,-1);
        t.down(down);KeyEvent canceled=new KeyEvent();canceled.canceled=true;t.studioVolumeUp(down,canceled);expect();
        t.down(up);KeyEvent delayed=new KeyEvent();delayed.time+=200;t.studioVolumeUp(up,delayed);expect(9,-1);
        t.down(up);Handler.advance(200);t.down(down);Handler.advance(200);t.up(up);t.up(down);expect(9,-1,10,-1);
        JNIWrappers.upHold=5;t.down(up);Handler.advance(400);t.up(up);expect(5,5,5);JNIWrappers.upHold=9;
        t.down(up);Handler.advance(200);JNIWrappers.enabled=false;t.up(up);expect(9,-1);
        check(!t.studioVolumeDown(up,new KeyEvent()),"disabled bindings must allow normal volume");
        JNIWrappers.enabled=true;t.down(up);t.cancelStudioVolume();Handler.advance(500);expect();
        System.out.println("PASS: tap history, held temporary tools, release/cancel/focus cleanup, delayed UI, repeat and overlapping key safety");
    }
}
'''
(out/'StudioVolumeInputTest.java').write_text(harness.replace('    /* PRODUCTION */',source.read_text()))