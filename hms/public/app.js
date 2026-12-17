const API='';
let currentUser=null, doctors=[];
const $=id=>document.getElementById(id);

async function request(path,options={}){
    const headers={'Content-Type':'application/json'};
    if(currentUser?.token) headers.Authorization='Bearer '+currentUser.token;

    const r=await fetch(API+path,{headers,...options});
    let data={};
    try{data=await r.json()}catch{}

    // Handle expired or invalid sessions.
    if(r.status===401&&currentUser?.token){
        currentUser=null;
        localStorage.removeItem('hmsUser');
        updateAccount();
        loadAppointments();
        throw new Error('Your session expired. Please sign in again.');
    }

    if(!r.ok) throw new Error(data.error||'Something went wrong.');
    return data;
}

function initials(name){
    return name.split(' ').map(x=>x[0]).slice(0,2).join('').toUpperCase();
}

async function loadDoctors(){
    try{
        doctors=await request('/api/doctors');
        updateDirectoryFilters();
        renderDoctors();
    }catch(e){
        $('doctorGrid').innerHTML='<p class="loading">Could not load the directory. Make sure the server is running.</p>';
    }
}

function updateDirectoryFilters(){
    const specialty=$('specialtyFilter');
    const city=$('cityFilter');
    const selectedSpecialty=specialty.value;
    const selectedCity=city.value;
    const specialties=[...new Set(doctors.map(d=>d.specialty).filter(Boolean))].sort();
    const cities=[...new Set(doctors.map(d=>d.city).filter(Boolean))].sort();

    specialty.innerHTML='<option value="">All specialties</option>'+specialties.map(value=>
        `<option value="${esc(value)}">${esc(value)}</option>`
    ).join('');
    city.innerHTML='<option value="">All cities</option>'+cities.map(value=>
        `<option value="${esc(value)}">${esc(value)}</option>`
    ).join('');

    if(specialties.includes(selectedSpecialty)) specialty.value=selectedSpecialty;
    if(cities.includes(selectedCity)) city.value=selectedCity;
}

function renderDoctors(){
    const q=$('doctorSearch').value.toLowerCase();
    const sp=$('specialtyFilter').value;
    const city=$('cityFilter').value;
    const minRating=Number($('ratingFilter')?.value||0);

    const list=doctors.filter(d=>
        (d.doctor+' '+d.specialty+' '+d.hospital).toLowerCase().includes(q)&&
        (!sp||d.specialty===sp)&&
        (!city||d.city===city)&&
        Number(d.rating)>=minRating
    );

    $('doctorGrid').innerHTML=list.length
        ?list.map(d=>`
            <article class="doctor-card">
                <div class="doctor-avatar">${initials(d.doctor)}</div>
                <h3>${esc(d.doctor)}</h3>
                <div class="specialty">${esc(d.specialty)}</div>
                <div class="hospital">${esc(d.hospital)} · ${esc(d.city)}${d.department?' · '+esc(d.department):''}</div>
                <div class="doctor-meta">
                    <span>★ ${Number(d.rating).toFixed(1)} rating</span>
                    <span>Rs. ${Number(d.fee).toLocaleString()}</span>
                </div>
                <button class="btn btn-primary" onclick="bookDoctor(${Number(d.id)})">Book appointment →</button>
                ${currentUser?.role==='patient'
                    ?`<button class="btn btn-outline" onclick="rateDoctor(${Number(d.id)})">Rate doctor</button>`
                    :''}
            </article>
        `).join('')
        :'<p class="loading">No specialists match those filters.</p>';
}

function esc(s){
    return String(s??'').replace(/[&<>"']/g,c=>({
        '&':'&amp;',
        '<':'&lt;',
        '>':'&gt;',
        '"':'&quot;',
        "'":'&#39;'
    }[c]));
}

function showModal(mode){
    $('modal').classList.add('open');
    setMode(mode);
}

function closeModal(){
    $('modal').classList.remove('open');
}

function setMode(mode){
    const reg=mode==='register';
    $('modalEyebrow').textContent=reg?'GET STARTED':'WELCOME BACK';
    $('modalTitle').textContent=reg?'Create your account':'Sign in';
    $('nameField').classList.toggle('hidden',!reg);
    $('roleField').classList.toggle('hidden',!reg);
    $('accountForm').elements.name.required=reg;
    $('formSubmit').textContent=reg?'Create account':'Sign in';
    $('formMessage').textContent='';
    $('switchMode').innerHTML=reg
        ?'Already registered? <button type="button">Sign in</button>'
        :'New here? <button type="button">Create an account</button>';

    $('switchMode').querySelector('button').onclick=()=>setMode(reg?'login':'register');
}

$('accountForm').addEventListener('submit',async e=>{
    e.preventDefault();

    const f=new FormData(e.target);
    const reg=!$('roleField').classList.contains('hidden');
    const body=Object.fromEntries(f.entries());

    try{
        const u=await request(reg?'/api/register':'/api/login',{
            method:'POST',
            body:JSON.stringify(body)
        });

        currentUser=u;
        localStorage.setItem('hmsUser',JSON.stringify(u));
        closeModal();
        updateAccount();
        await Promise.all([loadAppointments(),loadRecords()]);
    }catch(err){
        $('formMessage').textContent=err.message;
    }
});

function updateAccount(){
    if(!currentUser){
        $('account').innerHTML=`
            <button class="btn btn-outline" id="loginOpen">Sign in</button>
            <button class="btn btn-primary" id="registerOpen">Create account</button>
        `;
        $('loginOpen').onclick=()=>showModal('login');
        $('registerOpen').onclick=()=>showModal('register');
        return;
    }

    $('account').innerHTML=`
        <span style="font-size:12px;align-self:center">Hi, ${esc(currentUser.name.split(' ')[0])}</span>
        <button class="btn btn-outline" id="logout">Sign out</button>
    `;

    $('logout').onclick=async()=>{
        try{
            await request('/api/logout',{method:'POST'});
        }catch{}

        currentUser=null;
        localStorage.removeItem('hmsUser');
        updateAccount();
        loadAppointments();
    };
}

async function bookDoctor(id){
    if(!currentUser){
        showModal('login');
        return;
    }

    if(currentUser.role!=='patient'){
        alert('Only patient accounts can book appointments.');
        return;
    }

    const date=prompt('Enter appointment date and time (YYYY-MM-DD HH:MM):');
    if(!date)return;

    try{
        await request('/api/appointments',{
            method:'POST',
            body:JSON.stringify({
                patient_id:currentUser.id,
                doctor_id:id,
                appointment_at:date.replace('T',' ')
            })
        });

        alert('Appointment booked.');
        loadAppointments();
    }catch(e){
        alert(e.message);
    }
}

async function loadAppointments(){
    if(currentUser?.role==='admin'){
        $('appointmentPanel').innerHTML=`
            <h3>Administrator workspace</h3>
            <p>Onboard a hospital or add a doctor profile.</p>

            <form id="hospitalForm" class="admin-form">
                <strong>Add hospital</strong>
                <input name="name" placeholder="Hospital name" required>
                <input name="city" placeholder="City" required>
                <input name="address" placeholder="Address" required>
                <input name="phone" placeholder="Phone">
                <button class="btn btn-primary">Create hospital</button>
                <small id="hospitalMessage"></small>
            </form>

            <form id="departmentForm" class="admin-form">
                <strong>Add department</strong>
                <input name="name" placeholder="Department name" required>
                <select name="hospital_id" id="departmentHospitalSelect" required></select>
                <button class="btn btn-primary">Create department</button>
                <small id="departmentMessage"></small>
            </form>

            <form id="doctorForm" class="admin-form">
                <strong>Add doctor</strong>
                <input name="name" placeholder="Doctor name" required>
                <input name="email" type="email" placeholder="Doctor email" required>
                <input name="password" type="password" minlength="8" placeholder="Temporary password" required>
                <input name="specialty" placeholder="Specialty" required>
                <select name="department_id" id="adminDepartmentSelect"><option value="">No department assigned</option></select>
                <input name="fee" type="number" min="0" placeholder="Consultation fee">
                <select name="hospital_id" id="adminHospitalSelect" required></select>
                <button class="btn btn-primary">Create doctor profile</button>
                <small id="doctorMessage"></small>
            </form>

            <div id="auditPanel" class="admin-form">
                <strong>Recent system activity</strong>
                <div id="auditList"></div>
            </div>
        `;

        $('hospitalForm').onsubmit=async e=>{
            e.preventDefault();
            const f=Object.fromEntries(new FormData(e.target));

            try{
                await request('/api/hospitals',{
                    method:'POST',
                    body:JSON.stringify(f)
                });

                $('hospitalMessage').textContent='Hospital added.';
                e.target.reset();
                loadHospitalsForAdmin();
            }catch(err){
                $('hospitalMessage').textContent=err.message;
            }
        };

        $('departmentForm').onsubmit=async e=>{
            e.preventDefault();
            const f=Object.fromEntries(new FormData(e.target));
            try{
                await request('/api/departments',{method:'POST',body:JSON.stringify(f)});
                $('departmentMessage').textContent='Department created.';
                e.target.reset();
                await loadDepartmentsForAdmin();
            }catch(err){$('departmentMessage').textContent=err.message;}
        };

        $('doctorForm').onsubmit=async e=>{
            e.preventDefault();
            const f=Object.fromEntries(new FormData(e.target));

            try{
                await request('/api/doctors',{
                    method:'POST',
                    body:JSON.stringify(f)
                });

                $('doctorMessage').textContent='Doctor profile created.';
                e.target.reset();
                loadDoctors();
            }catch(err){
                $('doctorMessage').textContent=err.message;
            }
        };

        loadHospitalsForAdmin();
        loadDepartmentsForAdmin();
        loadAudit();
        return;
    }

    if(currentUser?.role==='doctor'){
        $('appointmentPanel').innerHTML=`
            <div class="empty-icon">✚</div>
            <h3>Doctor workspace</h3>
            <div class="admin-form">
                <strong>Your appointments</strong>
                <div id="doctorAppointmentList"><small>Loading appointments…</small></div>
                <div id="doctorNotices"></div>
            </div>
            <p>Enter a patient account ID to request their health notes. Access is granted only when that patient has an active consent for your doctor profile.</p>

            <form id="doctorLookupForm" class="admin-form">
                <label>Patient account ID</label>
                <input name="patient_id" type="number" min="1" required>
                <button class="btn btn-primary">View consented records</button>
                <small id="doctorLookupMessage"></small>
            </form>

            <div id="doctorRecordList"></div>
        `;

        try{
            const appointments=await request('/api/doctor/appointments');
            $('doctorAppointmentList').innerHTML=appointments.length?appointments.map(a=>`
                <div class="record-line">
                    <div><strong>${esc(a.patient)}</strong><small>Patient ID: ${esc(a.patient_id)} · ${esc(a.appointment_at)}</small></div>
                    <span>${esc(a.status.charAt(0).toUpperCase()+a.status.slice(1))}</span>
                </div>`).join(''):'<small>No appointments assigned to you yet.</small>';
            const doctorNotices=await request('/api/notifications');
            $('doctorNotices').innerHTML=doctorNotices.length?'<strong>Recent notifications</strong>'+doctorNotices.map(n=>`<p>${esc(n.message)} <small>${esc(n.created_at)}</small></p>`).join(''):'';
        }catch(err){$('doctorAppointmentList').textContent=err.message;}

        $('doctorLookupForm').onsubmit=async e=>{
            e.preventDefault();

            const id=new FormData(e.target).get('patient_id');

            try{
                const rows=await request('/api/records?patient_id='+id);

                $('doctorLookupMessage').textContent=rows.length
                    ?'Access approved.'
                    :'No records were found.';

                $('doctorRecordList').innerHTML=rows.map(r=>`
                    <div class="saved-note">
                        <strong>${esc(r.title)}</strong>
                        <p>${esc(r.details)}</p>
                        <small>${esc(r.created_at)}</small>
                    </div>
                `).join('');
            }catch(err){
                $('doctorLookupMessage').textContent=err.message;
                $('doctorRecordList').innerHTML='';
            }
        };

        return;
    }

    if(!currentUser||currentUser.role!=='patient'){
        $('appointmentPanel').innerHTML=`
            <div class="empty-icon">▦</div>
            <h3>Your next step starts here.</h3>
            <p>Sign in with a patient account to view your appointments.</p>
            <button class="btn btn-primary" id="appointmentLogin">Sign in to continue</button>
        `;

        $('appointmentLogin').onclick=()=>showModal('login');
        return;
    }

    try{
        const rows=await request('/api/appointments?patient_id='+currentUser.id);

        $('appointmentPanel').innerHTML=rows.length
            ?`<div class="appointment-list">
                ${rows.map(a=>`
                    <div class="record-line">
                        <span class="record-icon">▦</span>
                        <div>
                            <strong>${esc(a.doctor)} · ${esc(a.specialty)}</strong>
                            <small>${esc(a.hospital)} · ${esc(a.appointment_at)}</small>
                        </div>
                        <span class="${a.status==='booked'?'live-pill':''}">${esc(a.status.charAt(0).toUpperCase()+a.status.slice(1))}</span>
                        ${a.status==='booked'
                            ?`
                                <button class="btn btn-outline" onclick="manageAppointment(${Number(a.id)},'reschedule')">Reschedule</button>
                                <button class="btn btn-outline" onclick="manageAppointment(${Number(a.id)},'cancel')">Cancel</button>
                            `
                            :''}
                    </div>
                `).join('')}
            </div>`
            :`
                <div class="empty-icon">▦</div>
                <h3>No appointments yet.</h3>
                <p>Choose a specialist from the directory to book your first visit.</p>
                <a class="btn btn-primary" href="#directory">Find a doctor</a>
            `;

        const notices=await request('/api/notifications');

        if(notices.length){
            $('appointmentPanel').insertAdjacentHTML(
                'beforeend',
                '<div class="notice-list"><strong>Recent notifications</strong>'+
                notices.map(n=>`
                    <p>${esc(n.message)} <small>${esc(n.created_at)}</small></p>
                `).join('')+
                '</div>'
            );
        }
    }catch(e){
        $('appointmentPanel').textContent=e.message;
    }
}

$('loginOpen').onclick=()=>showModal('login');
$('registerOpen').onclick=()=>showModal('register');
$('appointmentLogin').onclick=()=>showModal('login');
$('modalClose').onclick=closeModal;

$('modal').addEventListener('click',e=>{
    if(e.target===$('modal'))closeModal();
});

['doctorSearch','specialtyFilter','cityFilter','ratingFilter'].forEach(id=>
    $(id).addEventListener('input',renderDoctors)
);

try{
    currentUser=JSON.parse(localStorage.getItem('hmsUser'));
}catch{}

updateAccount();
loadDoctors();
loadAppointments();

async function loadRecords(){
    if(!currentUser||currentUser.role!=='patient'){
        // Clear patient-specific values without deleting the form markup; a later patient login can reuse it.
        if($('patientIdLabel')) $('patientIdLabel').textContent='';
        if($('recordList')) $('recordList').innerHTML='<small>Sign in as a patient to view your notes.</small>';
        if($('consentActivity')) $('consentActivity').innerHTML='<small>Sign in as a patient to view consent activity.</small>';
        if($('doctorSelect')) $('doctorSelect').innerHTML='<option value="">Choose a doctor</option>';
        if($('consentToggle')) $('consentToggle').disabled=true;
        return;
    }

    try{
        $('patientIdLabel').textContent='Your patient account ID: '+currentUser.id+' (share only with a doctor you trust for this demo).';

        const rows=await request('/api/records?patient_id='+currentUser.id);

        $('recordList').innerHTML=rows.length
            ?rows.map(r=>`
                <div class="saved-note">
                    <strong>${esc(r.title)}</strong>
                    <p>${esc(r.details)}</p>
                    <small>${esc(r.created_at)}</small>
                </div>
            `).join('')
            :'<small>No notes saved yet.</small>';

        const consents=await request('/api/consents?patient_id='+currentUser.id);

        $('doctorSelect').innerHTML='<option value="">Choose a doctor</option>'+
            consents.map(c=>`
                <option value="${c.doctor_id}" data-active="${c.active}">
                    ${esc(c.doctor)} · ${esc(c.specialty)} ${c.active==='1'?'(access granted)':''}
                </option>
            `).join('');

        updateConsentButton();
        const activity=await request('/api/consent-activity?patient_id='+currentUser.id);
        $('consentActivity').innerHTML=activity.length?activity.map(a=>`<p>${esc(a.details)} <small>${esc(a.created_at)}</small></p>`).join(''):'<small>No consent activity yet.</small>';
    }catch(e){
        $('recordList').textContent=e.message;
    }
}

function updateConsentButton(){
    const opt=$('doctorSelect').selectedOptions[0];
    const active=opt?.dataset.active==='1';

    $('consentToggle').disabled=!opt?.value;
    $('consentToggle').textContent=active?'Revoke access':'Grant access';
}

$('recordForm').addEventListener('submit',async e=>{
    e.preventDefault();

    if(!currentUser||currentUser.role!=='patient')return;

    const f=new FormData(e.target);

    try{
        await request('/api/records',{
            method:'POST',
            body:JSON.stringify({
                patient_id:currentUser.id,
                title:f.get('title'),
                details:f.get('details')
            })
        });

        $('recordMessage').textContent='Note saved.';
        e.target.reset();
        loadRecords();
    }catch(err){
        $('recordMessage').textContent=err.message;
    }
});

$('doctorSelect').addEventListener('change',updateConsentButton);

$('consentToggle').addEventListener('click',async()=>{
    const opt=$('doctorSelect').selectedOptions[0];

    if(!opt?.value||!currentUser)return;

    const active=opt.dataset.active!=='1';

    try{
        await request('/api/consent',{
            method:'POST',
            body:JSON.stringify({
                patient_id:currentUser.id,
                doctor_id:Number(opt.value),
                active
            })
        });

        $('consentMessage').textContent=active?'Access granted.':'Access revoked.';
        await loadRecords();
    }catch(e){
        $('consentMessage').textContent=e.message;
    }
});

const originalUpdateAccount=updateAccount;

updateAccount=function(){
    originalUpdateAccount();
    loadRecords();
};

loadRecords();

async function manageAppointment(id,action){
    let body={appointment_id:id,action};

    if(action==='reschedule'){
        const at=prompt('New appointment date and time (YYYY-MM-DD HH:MM):');
        if(!at)return;
        body.appointment_at=at;
    }

    try{
        await request('/api/appointments/manage',{
            method:'POST',
            body:JSON.stringify(body)
        });

        loadAppointments();
    }catch(e){
        alert(e.message);
    }
}

async function rateDoctor(id){
    if(!currentUser||currentUser.role!=='patient')return;

    const entered=prompt('Rate this doctor from 1 to 5:');
    if(entered===null)return;
    const rating=Number(entered);

    if(!Number.isInteger(rating)||rating<1||rating>5){
        alert('Please enter a whole number between 1 and 5.');
        return;
    }

    const comment=prompt('Optional comment:')||'';

    try{
        await request('/api/ratings',{
            method:'POST',
            body:JSON.stringify({
                patient_id:currentUser.id,
                doctor_id:id,
                rating,
                comment
            })
        });

        alert('Rating saved.');
        loadDoctors();
    }catch(e){
        alert(e.message);
    }
}

async function loadHospitalsForAdmin(){
    try{
        const rows=await request('/api/hospitals');

        $('adminHospitalSelect').innerHTML=rows.map(h=>`
            <option value="${h.id}">${esc(h.name)} · ${esc(h.city)}</option>
        `).join('');
        if($('departmentHospitalSelect')) $('departmentHospitalSelect').innerHTML=$('adminHospitalSelect').innerHTML;
    }catch(e){
        $('doctorMessage').textContent=e.message;
    }
}

async function loadDepartmentsForAdmin(){
    try{
        const [rows,hospitals]=await Promise.all([request('/api/departments'),request('/api/hospitals')]);
        $('adminDepartmentSelect').innerHTML='<option value="">No department assigned</option>'+rows.map(d=>`<option value="${d.id}">${esc(d.name)} · ${esc(d.hospital)}</option>`).join('');
        $('departmentHospitalSelect').innerHTML=hospitals.map(h=>`<option value="${h.id}">${esc(h.name)} · ${esc(h.city)}</option>`).join('');
    }catch(e){$('departmentMessage').textContent=e.message;}
}

async function loadAudit(){
    try{
        const rows=await request('/api/audit');

        $('auditList').innerHTML=rows.length
            ?rows.map(a=>`
                <p class="audit-row">
                    <strong>${esc(a.action)}</strong> · ${esc(a.details)}
                    <small>${esc(a.created_at)}</small>
                </p>
            `).join('')
            :'<small>No activity recorded yet.</small>';
    }catch(e){
        $('auditList').textContent=e.message;
    }
}