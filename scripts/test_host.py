#!/usr/bin/env python3
"""Compile the production modules and test them without Minecraft or Android."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
ROOT = Path(__file__).resolve().parents[1]
BOT = [f'src/bot/{name}.cpp' for name in ('Bot', 'Executor', 'Pathfinder', 'World', 'Settings', 'Nbt', 'Litematic', 'Gzip')]
SIMULATOR = ['tests/sim', 'tests/navigation_fakes', 'tests']
TARGETS = {
 'nearby_actors': ['tests/nearby_actors_test.cpp'],
 'progression': ['tests/progression_test.cpp'],
 'night': ['tests/night_test.cpp'],
 'attribute_search': ['tests/attribute_search_test.cpp'],
 'player_attributes': ['tests/player_attributes_test.cpp'],
 'native_bridge': ['tests/native_bridge_test.cpp', 'src/core/NativeSlots23.cpp', 'src/core/Diagnostics.cpp'],
 'block_class': ['tests/block_class_test.cpp', 'tests/world_fixture.cpp', 'src/bot/Settings.cpp'],
 'placement': ['tests/placement_test.cpp', 'tests/world_fixture.cpp', 'src/bot/World.cpp', 'src/bot/Pathfinder.cpp', 'src/bot/Settings.cpp'],
 'nether': ['tests/nether_test.cpp', 'tests/world_fixture.cpp', 'src/bot/World.cpp', 'src/bot/Pathfinder.cpp', 'src/bot/Settings.cpp'],
 'navigation': ['tests/navigation_test.cpp', 'tests/world_fixture.cpp', 'src/bot/Executor.cpp', 'src/bot/Pathfinder.cpp', 'src/bot/World.cpp', 'src/bot/Settings.cpp'],
 'settings': ['tests/settings_test.cpp', 'src/bot/Settings.cpp'],
 'diagnostics': ['tests/diagnostics_test.cpp', 'src/core/Diagnostics.cpp'],
 'nbt': ['src/bot/test_nbt.cpp', 'src/bot/Nbt.cpp'],
 'litematic': ['src/bot/test_litematic.cpp', 'src/bot/Nbt.cpp', 'src/bot/Litematic.cpp', 'src/bot/Gzip.cpp'],
 'scenarios': ['tests/bot_sim_test.cpp', 'tests/sim/Game.cpp', *BOT],
 'natural_worlds': ['tests/world_sim_test.cpp', 'tests/sim/Game.cpp', *BOT],
}
HEADERS = {'navigation': ['tests/navigation_fakes'], 'scenarios': SIMULATOR, 'natural_worlds': SIMULATOR}
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--no-sanitize',action='store_true');a=p.parse_args()
 directory=ROOT/'build/host-tests';directory.mkdir(parents=True,exist_ok=True)
 env=os.environ.copy()
 # LeakSanitizer cannot run under ptrace in some hosted executors. ASan and
 # UBSan stay enabled. CI may opt into leak checks with ASAN_OPTIONS.
 env.setdefault('ASAN_OPTIONS','detect_leaks=0')
 env.setdefault('UBSAN_OPTIONS','halt_on_error=1:print_stacktrace=1')
 flags=['-std=c++20','-g1','-O1','-pthread','-fno-omit-frame-pointer']
 if not a.no_sanitize:flags+=['-fsanitize=address,undefined']
 compiler=shlex.split(env.get('CXX','c++'))
 results={}
 targets=dict(TARGETS)
 javac=shutil.which('javac')
 java_home=env.get('JAVA_HOME') or (str(Path(javac).resolve().parents[1]) if javac else '')
 jni=Path(java_home)/'include' if java_home else None
 system_jni=next((jni/d for d in ('linux','darwin','win32') if (jni/d/'jni_md.h').is_file()),None) if jni else None
 if jni and (jni/'jni.h').is_file() and system_jni:
  targets['input_release']=['tests/input_release_test.cpp','src/core/AttackInput.cpp']
 else:
  print('Skipping JNI input test: JDK headers unavailable',flush=True)
 # The library of the game's components comes with the Android build; without it that way is left out.
 entt=next((Path(p) for p in (env.get('ENTT_INCLUDE',''),ROOT/'.cache/build-deps/entt/src') if p and (Path(p)/'entt/entt.hpp').is_file()),None)
 if entt:targets['player_component']=['tests/player_component_test.cpp','src/core/Hunger.cpp']
 else:print('Skipping the component test: EnTT is not here (ENTT_INCLUDE)',flush=True)
 headers={name:['-I'+str(ROOT/path) for path in HEADERS.get(name,[])] for name in targets}
 if 'input_release' in targets:headers['input_release']=['-I'+str(jni),'-I'+str(system_jni)]
 if entt:headers['player_component']=['-I'+str(entt),'-DENTT_PACKED_PAGE=128','-DENTT_SPARSE_PAGE=2048']
 def compile_unit(source,includes,output):
  command=compiler+flags+includes+['-I'+str(ROOT/'tests/fakes'),'-I'+str(ROOT/'src'),'-I'+str(ROOT/'include')]
  command+=['-MMD','-c',str(ROOT/source),'-o',str(output)]
  # Unchanged since the last run: same command, and nothing it read is newer.
  recorded,depends=output.with_suffix('.cmd'),output.with_suffix('.d')
  if output.is_file() and depends.is_file() and recorded.is_file() and recorded.read_text()==shlex.join(command):
   inputs=[Path(p) for p in depends.read_text().split(':',1)[1].replace('\\\n',' ').split()]
   if all(p.is_file() and p.stat().st_mtime<output.stat().st_mtime for p in inputs):return str(output)
  recorded.unlink(missing_ok=True)
  subprocess.run(command,check=True,env=env);recorded.write_text(shlex.join(command));return str(output)
 # Every source is compiled once for each set of headers, side by side, and the
 # finished tests run side by side as well.
 print('Compiling',len(targets),'host tests',flush=True)
 with ThreadPoolExecutor(min(4,os.cpu_count() or 1)) as pool:
  units={}
  for name,sources in targets.items():
   for source in sources:
    key=(source,tuple(headers[name]))
    if key not in units:units[key]=pool.submit(compile_unit,source,headers[name],directory/f'{Path(source).stem}-{name}.o')
  def link(name,sources):
   objects=[units[source,tuple(headers[name])].result() for source in sources]
   subprocess.run(compiler+flags+objects+['-lz','-o',str(directory/name)],check=True,env=env)
  for name,sources in targets.items():link(name,sources)
  def run(name):
   args=[str(directory/name)]
   if name in ('native_bridge','diagnostics'):
    trace=directory/(name+'.jsonl');trace.unlink(missing_ok=True);args.append(str(trace))
   return subprocess.run(args,env=env,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
  # The simulator uses every core by itself.
  busy=[name for name in targets if name in ('scenarios','natural_worlds')]
  running=[(name,pool.submit(run,name)) for name in targets if name not in busy]
  running+=[(name,None) for name in busy]
  for name,job in running:
   done=job.result() if job else run(name)
   print(f'--- {name}',done.stdout.rstrip(),sep='\n',flush=True)
   results[name]='passed' if done.returncode==0 else 'failed'
 failed=[name for name,result in results.items() if result!='passed']
 if failed:raise RuntimeError('failed: '+', '.join(failed))
 for name in ('native_bridge','diagnostics'):
  rows=[json.loads(line) for line in (directory/(name+'.jsonl')).read_text(encoding='utf-8').splitlines()]
  assert rows and all(set(row)=={'time_ms','category','message','request_id','screen_generation'} for row in rows)
  if name=='native_bridge':
   categories={r['category'] for r in rows}
   assert {'ui.queue','ui.craft','ui.transfer','ui.cancel','ui.timeout'}<=categories
  else:
   assert rows[0]['message']=='quote " and backslash \\ and newline\n'
   assert rows[0]['request_id']==7 and rows[0]['screen_generation']==9
   assert rows[1]['message'].startswith('aá') and len(rows[1]['message'].encode())<=2048
   assert rows[2]['message']=='ok:�;���;valid:😀'
  results[name+'_jsonl']='passed'
 subprocess.run([sys.executable,'-m','unittest','discover','-s',str(ROOT/'tests'),'-p','test_*.py','-v'],check=True,cwd=ROOT,env=env)
 results['python']='passed'
 (directory/'results.json').write_text(json.dumps({'results':results,'sanitizers':[] if a.no_sanitize else ['address','undefined'],'minecraft_runtime_test':False},indent=2)+'\n')
 print('Host validation passed; this does not certify Minecraft runtime compatibility.')
 return 0
if __name__=='__main__':
 try:raise SystemExit(main())
 except (subprocess.CalledProcessError,AssertionError,OSError,RuntimeError) as error:
  print('Host validation failed:',error,file=sys.stderr);raise SystemExit(1)
