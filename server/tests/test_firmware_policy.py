"""Policy pinning and report evidence; no actual firmware or driver tools run."""
from io import BytesIO
import json

import pytest
from pypdf import PdfReader
from pydantic import ValidationError
from repxe.routines import Step
from test_api import auth
from test_pxe import lab
from test_routines import select, managed_ticket
from test_workflows import install_media
from test_job_reports import start_with_specs


def prepare(c, root, profile, skip=None):
    install_media(root)
    windows={'id':'windows','kind':'windows','profile_id':profile['id']}
    if skip is not None:windows['skip_firmware_updates']=skip
    result=c.post('/api/routines',headers=auth(),json={'name':'Firmware policy','steps':[
        {'id':'boot','kind':'boot'},windows,{'id':'finish','kind':'finish'}]})
    assert result.status_code==201,result.text
    uid=result.json()['id']
    assert c.post('/api/routines/'+uid+'/publish',headers=auth(),json={'expected_generation':1}).status_code==200
    assert c.put('/api/routine-settings',headers=auth(),json={'default_id':uid}).status_code==200
    select(c)
    return managed_ticket(c)


def enroll(c,ticket,version):
    return c.post('/api/pxe/enroll',headers={'Authorization':'Bearer '+ticket},json={
        'manufacturer':'Example','model':'VM','client_version':version,'managed_selection':True,
        'targets':[{'identity':'serial:LAB-001','size_bytes':64*1024**3}]})


def test_firmware_policy_is_strict_and_defaults_to_skip():
    assert Step(id='windows',kind='windows').skip_firmware_updates is True
    assert Step(id='windows',kind='windows',skip_firmware_updates=False).skip_firmware_updates is False
    for invalid in ('false',0,1,None):
        with pytest.raises(ValidationError):Step(id='windows',kind='windows',skip_firmware_updates=invalid)


def test_skip_requires_a_capable_winpe_and_is_pinned_to_selection(lab):
    c,root,p=lab;ticket=prepare(c,root,p)
    old=enroll(c,ticket,'0.14.3')
    assert old.status_code==409 and '0.14.4' in old.text
    result=enroll(c,ticket,'0.14.4');assert result.status_code==201,result.text
    assert result.json()['automation']['skipFirmwareUpdates'] is True
    headers={'Authorization':'Bearer '+result.json()['token']}
    body={'profile_id':p['id'],'target_identity':'serial:LAB-001'}
    assert c.post('/api/pxe/select',headers=headers,json={**body,'skipFirmwareUpdates':False}).status_code==422
    chosen=c.post('/api/pxe/select',headers=headers,json=body)
    assert chosen.status_code==200,chosen.text
    assert chosen.json()['skipFirmwareUpdates'] is True


def test_allow_firmware_is_explicit_and_compatible_with_older_media(lab):
    c,root,p=lab;ticket=prepare(c,root,p,False)
    result=enroll(c,ticket,'0.14.3');assert result.status_code==201,result.text
    assert result.json()['automation']['skipFirmwareUpdates'] is False
    headers={'Authorization':'Bearer '+result.json()['token']}
    chosen=c.post('/api/pxe/select',headers=headers,json={'profile_id':p['id'],'target_identity':'serial:LAB-001'})
    assert chosen.status_code==200 and chosen.json()['skipFirmwareUpdates'] is False


def test_skipped_firmware_is_separate_report_and_pdf_evidence(lab):
    c,root,p=lab;_,job=start_with_specs(c,p)
    native={'skipFirmwareUpdates':True,
        'offlineDrivers':[{'inf':'BIOS&flash.inf','status':'skipped-firmware-policy','reason':'firmware-class'}],
        'driverActions':[{'inf':'ssd.inf','status':'skipped-firmware-policy','reason':'firmware-class-guid'},
                         {'inf':'ethernet.inf','status':'installed','exitCode':0}]}
    with c.app.state.store.db() as db:
        db.execute("UPDATE jobs SET stage='complete',report=? WHERE id=?",(json.dumps({'native':native}),job))
    data=c.get('/api/job-reports/'+job,headers=auth()).json()
    assert data['skip_firmware_updates'] is True
    assert data['firmware_updates_skipped']==[
        {'inf':'BIOS&flash.inf','phase':'Offline','reason':'firmware-class'},
        {'inf':'ssd.inf','phase':'Windows','reason':'firmware-class-guid'}]
    response=c.get('/api/job-reports/'+job+'/pdf',headers=auth())
    assert response.status_code==200,response.text
    text='\n'.join(page.extract_text() for page in PdfReader(BytesIO(response.content)).pages)
    assert 'Firmware update policy' in text and '2 package(s) skipped' in text
    assert 'BIOS&flash.inf' in text and 'ssd.inf' in text


def test_old_or_malformed_optional_firmware_evidence_remains_readable(lab):
    c,root,p=lab;_,job=start_with_specs(c,p)
    with c.app.state.store.db() as db:
        db.execute('UPDATE jobs SET report=? WHERE id=?',(json.dumps({'native':{
            'skipFirmwareUpdates':'not-a-boolean','offlineDrivers':5,'driverActions':{}}}),job))
    data=c.get('/api/job-reports/'+job,headers=auth()).json()
    assert data['skip_firmware_updates'] is None and data['firmware_updates_skipped']==[]


def test_incomplete_copyinf_package_has_readable_report_evidence(lab):
    c,root,p=lab;_,job=start_with_specs(c,p)
    detail='Missing CopyINF dependency: DisplayAudio/11.2/IntcDAud.inf'
    native={'skipFirmwareUpdates':True,'driverActions':[{'inf':'iigd_dch.inf',
        'status':'skipped-firmware-policy','reason':'firmware-inspection-unavailable','inspectionError':detail}]}
    with c.app.state.store.db() as db:
        db.execute('UPDATE jobs SET report=? WHERE id=?',(json.dumps({'native':native}),job))
    data=c.get('/api/job-reports/'+job,headers=auth()).json()
    assert data['firmware_updates_skipped'][0]['detail']==detail
    response=c.get('/api/job-reports/'+job+'/pdf',headers=auth())
    assert response.status_code==200,response.text
    text='\n'.join(page.extract_text() for page in PdfReader(BytesIO(response.content)).pages)
    assert 'firmware-inspection-unavailable' in text and 'DisplayAudio/11.2/IntcDAud.inf' in text
