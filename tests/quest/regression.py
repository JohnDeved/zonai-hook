import subprocess
clear='call quest.clear HotSpringEgg'
get='call quest.tracked'
def run(mode, commands, count):
    text=subprocess.check_output(['./mock','./kit/sdk.dylib',mode],text=True,input='\n'.join(commands)+'\n')
    rows=text.split('<<<END>>>\n')
    assert rows.pop().strip()==f'dispatches={count}' and len(rows)==len(commands), (mode,text)
    return [r.strip() for r in rows]
for mode in ['success','delayed']:
    before,status,retry,pending,_,zero,zero2,repeat,after=run(mode,['quests',clear,clear,get,'commit',get,get,clear,'quests'],1)
    assert status==('= 1' if mode=='success' else '= 2')
    assert retry==repeat=='= 0'
    assert zero==zero2 and zero.splitlines()==['= 0','out = ','out = ','out ='],repr(zero)
    assert pending==zero if mode=='success' else 'out = HotSpringEgg' in pending
    assert 'FindHotSpring selected' in before and before.replace(' selected','')==after
    print(mode,'OK')
for mode in 'wrong missing unknown complete restore no-manager no-player mismatch stale none'.split():
    before,status,after=run(mode,[get,clear,get],0)
    assert status=='= 0' and before==after,(mode,status)
    print(mode,'refused OK')
for mode in 'ignored replacement read-error progress'.split():
    assert run(mode,[clear],1)==['= -1'],mode
    print(mode,'indeterminate OK')
for arg in ['MinusYiga','none','unknown','hotspringegg','','HotSpringEgg extra']:
    result,prior=run('success',['call quest.clear '+arg,get],0)
    assert (result=='= 0' or 'needs exactly' in result) and 'out = HotSpringEgg' in prior,repr(result)
print('Six invalid requests refused OK')
