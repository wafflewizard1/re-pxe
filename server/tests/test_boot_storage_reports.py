"""Boot-critical carryover evidence from synthetic native completion reports."""
from io import BytesIO
import json
from pypdf import PdfReader
from test_api import auth
from test_pxe import lab
from test_job_reports import start_with_specs

def test_boot_storage_identity_and_both_servicing_results_are_reported(lab):
    c,root,profile=lab;_,job=start_with_specs(c,profile)
    native={'offlineDrivers':[{'source':'winpe-active-dell-storage','inf':'iaStorVD.inf',
        'service':'iaStorVD','driverVersion':'19.5.1.1040','provider':'Intel Corporation',
        'status':'prepared','recoveryStatus':'prepared','required':True},
        {'inf':'unrelated.inf','status':'prepared'}]}
    with c.app.state.store.db() as db:
        db.execute('UPDATE jobs SET report=? WHERE id=?',(json.dumps({'native':native}),job))
    data=c.get('/api/job-reports/'+job,headers=auth()).json()
    assert data['boot_storage_drivers']==[{'inf':'iaStorVD.inf','service':'iaStorVD',
        'version':'19.5.1.1040','provider':'Intel Corporation','windows_status':'prepared','recovery_status':'prepared'}]
    response=c.get('/api/job-reports/'+job+'/pdf',headers=auth());assert response.status_code==200
    text='\n'.join(p.extract_text() for p in PdfReader(BytesIO(response.content)).pages)
    assert 'Dell boot storage' in text and 'iaStorVD.inf' in text and '19.5.1.1040' in text

def test_old_or_incomplete_optional_boot_storage_evidence_is_safe(lab):
    c,root,profile=lab;_,job=start_with_specs(c,profile)
    for offline in (None,5,{},[None,{'inf':'ordinary.inf'}]):
        with c.app.state.store.db() as db:
            db.execute('UPDATE jobs SET report=? WHERE id=?',(json.dumps({'native':{'offlineDrivers':offline}}),job))
        assert c.get('/api/job-reports/'+job,headers=auth()).json()['boot_storage_drivers']==[]
