#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile the production pen tracker with small Android API fakes."""
from pathlib import Path
import shutil,sys
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
root=Path(__file__).resolve().parents[1]
files={
'android/content/Context.java':'''package android.content;
public abstract class Context {public static final int MODE_PRIVATE=0;public abstract SharedPreferences getSharedPreferences(String name,int mode);}''',
'android/content/SharedPreferences.java':'''package android.content;
public interface SharedPreferences {long getLong(String key,long fallback);Editor edit();interface Editor {Editor putLong(String key,long value);void apply();}}''',
'android/os/SystemClock.java':'''package android.os;public class SystemClock {public static long now;public static long uptimeMillis(){return now;}}''',
'android/view/MotionEvent.java':'''package android.view;
public class MotionEvent {
 public static final int ACTION_DOWN=0,ACTION_UP=1,ACTION_MOVE=2,ACTION_CANCEL=3,ACTION_POINTER_DOWN=5,ACTION_POINTER_UP=6,ACTION_HOVER_MOVE=7,ACTION_HOVER_ENTER=9,ACTION_HOVER_EXIT=10;
 public static final int TOOL_TYPE_FINGER=1,TOOL_TYPE_STYLUS=2,TOOL_TYPE_ERASER=4;
 private final int action;private final int[] tools;
 public MotionEvent(int a,int... t){action=a;tools=t;}public int getActionMasked(){return action;}public int getPointerCount(){return tools.length;}public int getToolType(int i){return tools[i];}
}''',
'org/krita/android/StudioPenActivityTest.java':'''package org.krita.android;
import android.content.*;import android.view.MotionEvent;import android.os.SystemClock;
public class StudioPenActivityTest {
 static class Store implements SharedPreferences,SharedPreferences.Editor {long saved,pending;int writes;public long getLong(String k,long fallback){return saved==0?fallback:saved;}public Editor edit(){return this;}public Editor putLong(String k,long v){pending=v;return this;}public void apply(){saved=pending;++writes;}}
 static class App extends Context {Store store=new Store();public SharedPreferences getSharedPreferences(String n,int m){return store;}}
 static void check(boolean ok,String why){if(!ok)throw new AssertionError(why);}
 public static void main(String[] args)throws Exception {
  App app=new App();StudioPenActivity pen=new StudioPenActivity(app);
  check(pen.lastUse()==0,"invented past pen history");
  for(int a:new int[]{0,1,2,5,6})pen.onTouch(new MotionEvent(a,MotionEvent.TOOL_TYPE_FINGER));
  for(int a:new int[]{3,7,9,10,11})pen.onTouch(new MotionEvent(a,MotionEvent.TOOL_TYPE_STYLUS));
  check(pen.lastUse()==0&&app.store.writes==0,"finger/hover/cancel counted as pen contact");
  pen.onTouch(new MotionEvent(0,MotionEvent.TOOL_TYPE_STYLUS));long first=pen.lastUse();
  check(first>0&&app.store.saved==first&&app.store.writes==1,"first contact not saved");Thread.sleep(5);
  for(int i=0;i<200;++i){SystemClock.now+=10;pen.onTouch(new MotionEvent(2,MotionEvent.TOOL_TYPE_STYLUS));}
  check(pen.lastUse()>=first&&app.store.writes==1,"drawing wrote preferences per event");
  Thread.sleep(5);SystemClock.now=31000;pen.onTouch(new MotionEvent(1,MotionEvent.TOOL_TYPE_ERASER));
  check(app.store.writes==2&&app.store.saved==pen.lastUse(),"eraser contact or periodic save failed");
  pen.flush();check(app.store.writes==2,"unchanged timestamp caused a write");
  Thread.sleep(5);SystemClock.now=32000;pen.onTouch(new MotionEvent(2,MotionEvent.TOOL_TYPE_STYLUS));
  check(app.store.writes==2,"short interval was not throttled");pen.flush();
  check(app.store.writes==3&&app.store.saved==pen.lastUse(),"background flush lost latest contact");
  StudioPenActivity restarted=new StudioPenActivity(app);check(restarted.lastUse()==pen.lastUse(),"restart lost last use");
  Thread.sleep(5);restarted.onTouch(new MotionEvent(0,MotionEvent.TOOL_TYPE_FINGER,MotionEvent.TOOL_TYPE_STYLUS));
  check(app.store.writes==4,"mixed pointers or first contact after restart failed");
  System.out.println("PASS: only pen contact recorded, no hover/finger history, throttled writes, background flush and restart retention");
 }
}'''
}
for name,body in files.items():
 p=out/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(body)
shutil.copyfile(root/'mobile_core/StudioPenActivity.java',out/'org/krita/android/StudioPenActivity.java')

# Optional whole-pipeline check: the raw-finger patch owns the single dispatcher.
if len(sys.argv)>2:
 activity=Path(sys.argv[2]).read_text()
 assert activity.count('boolean dispatchTouchEvent(')==1, 'duplicate Android dispatcher'
 assert 'if (studioPenActivity != null && event != null) studioPenActivity.onTouch(event);' in activity