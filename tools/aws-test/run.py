"""Own control of one test server. URLs and keys are never printed."""
import sys,os,json,subprocess,time,datetime,base64,importlib.util
H=os.path.dirname(os.path.abspath(__file__)); B='pileup-lab-wasm-build-821421640982'; R='eu-west-2'; P='claude-agent'
spec=importlib.util.spec_from_file_location('ps',os.path.join(H,'..','wasm-build','presign_s3_put.py')); ps=importlib.util.module_from_spec(spec); spec.loader.exec_module(ps)
def aws(*a,check=True):
    r=subprocess.run(['aws',*a,'--profile',P,'--region',R,'--output','json'],capture_output=True,text=True)
    if r.returncode and check: raise SystemExit(r.stderr)
    return r
def st(): return json.load(open(H+'/state.json'))
def launch(dry):
    c=json.loads(subprocess.run(['aws','configure','export-credentials','--profile',P],capture_output=True,text=True,check=True).stdout)
    rid=datetime.datetime.now(datetime.timezone.utc).strftime('gpu-%Y%m%d-%H%M%S'); pre=f'runs/{rid}'
    s=lambda m,b,k,r=R: ps.presign_s3_url(m,b,k,r,10800,c['AccessKeyId'],c['SecretAccessKey'],c.get('SessionToken'))
    urls={'cmd':[s('GET',B,f'{pre}/cmd/{i}.ps1') for i in range(60)],'out':[s('PUT',B,f'{pre}/out/{i}.txt') for i in range(60)],
      'file':[s('PUT',B,f'{pre}/file/{i}') for i in range(40)],
      'driver':s('GET','nvidia-gaming','windows/latest/621.47_Cloud_Gaming_win10_win11_server2022_dch_64bit_international.exe','us-east-1')}
    f=H+'/urls.json'; json.dump(urls,open(f,'w'))
    if not dry:
        aws('s3','cp',f,f's3://{B}/{pre}/urls.json'); aws('s3','cp',H+'/agent.ps1',f's3://{B}/{pre}/agent.ps1')
    os.remove(f)
    ud=f'''<powershell>
$b='C:\\vds'; New-Item -ItemType Directory -Force $b | Out-Null
[datetime]::UtcNow.AddMinutes(94).ToString('o') | Set-Content "$b\\deadline.txt"
$sys=New-ScheduledTaskPrincipal -UserId SYSTEM -RunLevel Highest
$set=New-ScheduledTaskSettingsSet -StartWhenAvailable -ExecutionTimeLimit 0
Register-ScheduledTask VDS-Deadline -Force -Principal $sys -Settings $set -Trigger (New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(95)) -Action (New-ScheduledTaskAction -Execute shutdown.exe -Argument '/s /f /t 0')
curl.exe -s -f --retry 10 -o "$b\\urls.json" "{s('GET',B,pre+'/urls.json')}"
curl.exe -s -f --retry 10 -o "$b\\agent.ps1" "{s('GET',B,pre+'/agent.ps1')}"
Register-ScheduledTask VDS-Agent -Force -Principal $sys -Settings $set -Trigger (New-ScheduledTaskTrigger -AtStartup) -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument '-NoProfile -ExecutionPolicy Bypass -File C:\\vds\\agent.ps1')
Start-ScheduledTask VDS-Agent
</powershell>'''
    req={'ImageId':'ami-0b3cc00d5712dee23','InstanceType':'g7e.2xlarge','MinCount':1,'MaxCount':1,'SubnetId':'subnet-0a83ff4fb6c000547','SecurityGroupIds':['sg-074327fac0ac69633'],
     'InstanceInitiatedShutdownBehavior':'terminate','ClientToken':rid,'MetadataOptions':{'HttpTokens':'required','HttpEndpoint':'enabled'},
     'InstanceMarketOptions':{'MarketType':'spot','SpotOptions':{'MaxPrice':'2.00','SpotInstanceType':'one-time','InstanceInterruptionBehavior':'terminate'}},
     'BlockDeviceMappings':[{'DeviceName':'/dev/sda1','Ebs':{'VolumeSize':60,'VolumeType':'gp3','Encrypted':True,'DeleteOnTermination':True}}],
     'TagSpecifications':[{'ResourceType':t,'Tags':[{'Key':'Name','Value':'pileup-lab-'+rid},{'Key':'Project','Value':'pileup-lab'}]} for t in ('instance','volume')],
     'UserData':ud}
    f=H+'/req.json'; json.dump(req,open(f,'w'))
    r=aws('ec2','run-instances','--cli-input-json','file://'+f,*(['--dry-run'] if dry else []),check=False); os.remove(f)
    if r.returncode: print(r.stderr); return
    i=json.loads(r.stdout)['Instances'][0]; json.dump({'id':i['InstanceId'],'rid':rid,'t':time.time(),'n':0},open(H+'/state.json','w')); print(i['InstanceId'],rid,i['Placement'],i['LaunchTime'])
def cmd(path,wait):
    s=st(); n=s['n']; aws('s3','cp',path,f"s3://{B}/runs/{s['rid']}/cmd/{n}.ps1"); s['n']=n+1; json.dump(s,open(H+'/state.json','w')); out(n,wait)
def out(n,wait):
    s=st(); e=time.time()+wait
    while time.time()<e:
        r=aws('s3','cp',f"s3://{B}/runs/{s['rid']}/out/{n}.txt",f'{H}/out{n}.txt',check=False)
        if r.returncode==0: print(f'#{n}',open(f'{H}/out{n}.txt',encoding='utf-8',errors='replace').read()[-9000:]); return
        time.sleep(5)
    print(f'#{n} no output yet')
def get(i,to): s=st(); print(aws('s3','cp',f"s3://{B}/runs/{s['rid']}/file/{i}",to,check=False).stderr or 'ok')
def state(): print(aws('ec2','describe-instances','--instance-ids',st()['id'],'--query','Reservations[].Instances[].[InstanceId,State.Name,StateTransitionReason,LaunchTime]').stdout)
def guard():
    s=st(); time.sleep(max(0,s['t']+103*60-time.time())); aws('ec2','terminate-instances','--instance-ids',s['id'],check=False); state()
def kill(): print(aws('ec2','terminate-instances','--instance-ids',st()['id']).stdout)
a=sys.argv
{'dry':lambda:launch(True),'launch':lambda:launch(False),'cmd':lambda:cmd(a[2],int(a[3])),'out':lambda:out(int(a[2]),int(a[3])),'get':lambda:get(a[2],a[3]),'state':state,'guard':guard,'kill':kill}[a[1]]()
