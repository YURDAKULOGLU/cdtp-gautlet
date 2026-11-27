from docx import Document
from docx.shared import Pt
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from copy import deepcopy
from zipfile import ZipFile, ZIP_DEFLATED
from pathlib import Path
import io, hashlib, json

base=Path('work/reference.docx')
d=Document(base)
P=list(d.paragraphs)

def write(cell,text,size=10,bold=False):
    p=cell.paragraphs[0]
    for nested in list(cell._tc.findall(qn('w:tbl'))): cell._tc.remove(nested)
    for child in list(p._p):
        if child.tag != qn('w:pPr'): p._p.remove(child)
    for pp in list(cell.paragraphs)[1:]: cell._tc.remove(pp._p)
    for k,line in enumerate(text.split('\n')):
        pp=p if k==0 else cell.add_paragraph()
        pp.alignment=WD_ALIGN_PARAGRAPH.LEFT
        pp.paragraph_format.space_before=Pt(3)
        pp.paragraph_format.space_after=Pt(3)
        pp.paragraph_format.line_spacing=1.0
        pp.paragraph_format.keep_with_next=False
        pp.paragraph_format.widow_control=True
        r=pp.add_run(line); r.font.name='Arial'; r.font.size=Pt(size); r.bold=bold
        r.font.color.rgb=__import__('docx').shared.RGBColor(0,0,0)
    tcpr=cell._tc.get_or_add_tcPr()
    mar=tcpr.find(qn('w:tcMar'))
    if mar is None: mar=OxmlElement('w:tcMar'); tcpr.append(mar)
    for edge,val in [('top',50),('bottom',50),('left',65),('right',65)]:
        e=OxmlElement('w:'+edge); e.set(qn('w:w'),str(val)); e.set(qn('w:type'),'dxa'); mar.append(e)

def para_after(anchor,text):
    p=OxmlElement('w:p'); anchor.addnext(p)
    from docx.text.paragraph import Paragraph
    pp=Paragraph(p,d._body)
    pp.paragraph_format.space_before=Pt(5); pp.paragraph_format.space_after=Pt(4)
    pp.paragraph_format.line_spacing=1.0
    r=pp.add_run(text); r.font.name='Arial'; r.font.size=Pt(10)
    return p

# Source geometry, logo, footer and styles remain. Editable text is Arial 10.
for t in d.tables:
    for row in t.rows:
        pr=row._tr.get_or_add_trPr()
        for h in list(pr.findall(qn('w:trHeight'))): pr.remove(h)

meta=d.tables[0]
write(meta.cell(0,0),'Proje Başlığı: İki Tekerlekli Ev İçi Hasta Destek Robotu',bold=True)
write(meta.cell(1,0),'Proje Yönetim Planı Teslim Tarihi: … / … / 2026')
extra=deepcopy(meta.rows[7]._tr); meta.rows[8]._tr.addprevious(extra)
team=[('Emre Erçin','','BLM'),('Havva Nur Özkızmaz','','BME'),('Samet Demircioğlu','','EHM'),('Muhammed Murat Gürbüz','','ELM'),('Nisa Akbaba','','KOM'),('Ahmet Yurdakul','','EHM')]
for i,(name,num,dep) in enumerate(team,3):
    for c,txt in enumerate([str(i-2),name+' – '+num,dep,'']):
        write(meta.cell(i,c),txt)
        if c in [0,2]: meta.cell(i,c).paragraphs[0].alignment=WD_ALIGN_PARAGRAPH.CENTER
write(meta.cell(9,1),'[Danışman adı soyadı]')
write(meta.cell(9,2),'')

summary='''Bu projede, ev içinde ilaç kutusu gibi küçük nesneleri taşıyabilen, iki tekerlek üzerinde aktif dengesini koruyan bir hasta destek robotu geliştirilmesi amaçlanmaktadır. Sistem; dengeli hareket, GestureArm tabanlı kablosuz eldiven kontrolü, küçük nesne taşıma alanı, kızılötesi (IR) destekli şarj istasyonuna son yaklaşım ve mobil uygulama üzerinden telemetri işlevlerini bir araya getirecektir.
Eldivendeki ESP32 ve MPU6050 ile elin yönelimi ölçülecek; ileri, geri, sola dön, sağa dön ve dur komutları ESP-NOW üzerinden robota iletilecektir. Flex sensörü kullanılmayacaktır. Robottaki ESP32, eğim ölçümlerinden yararlanarak PID tabanlı denge kontrolünü yürütecektir. Dur komutunda hareket referansı sıfırlanacak ve aktif denge korunacaktır. Mobil uygulama Wi-Fi üzerinden izleme ve raporlama sağlayacak; temel denge ve eldiven kontrolü telefondan bağımsız çalışacaktır.
Çalışma, altı kişilik disiplinler arası ekiple 14 hafta ve final haftasına yayılan yedi iş paketinde yürütülecektir. Önce temel denge sistemi doğrulanacak; ardından eldiven, taşıma, şarj ve mobil uygulama işlevleri bütünleştirilecektir. Başarı; beş komutun çalışması, komuta tepki ve bağlantı kaybı algılama sürelerinin en fazla iki saniye olması, dengeli taşıma, IR ile son yaklaşım ve telemetri testleriyle değerlendirilecektir.
Maliyet, parça temini, üretilebilirlik, bakım ve enerji kullanımı tasarımda gözetilecektir. Kullanıcı güvenliği için hız ve motor sınırları, düşme algılama, güvenli duruş ve şarj korumaları ele alınacaktır. Prototip ilaç kutusu taşımaya yöneliktir; otomatik ilaç verme ve klinik değerlendirme kapsam dışındadır.'''
write(d.tables[1].cell(1,0),summary)
write(d.tables[1].cell(2,0),'Anahtar Kelimeler: İki tekerlekli robot, aktif denge, PID, GestureArm, ESP-NOW, IR şarj istasyonu, hasta destek.')

objectives='''Amaç
Ev içi düz zemin koşullarında küçük nesne taşımaya yardımcı olan; aktif denge, el hareketiyle kontrol, şarj istasyonuna yerleşme ve mobil izleme işlevlerini bütünleştiren bir mühendislik prototipi geliştirmektir.
Ölçülebilir hedefler
1. Aktif denge: Robotun yüksüz ve seçilecek deneme yüküyle duruş ve hareket sırasında dengeyi koruması hedeflenecektir. Önerilen kabul testi, her koşulda üç tekrar boyunca 60 saniye devrilmeden çalışmadır. Yük, hız, zemin ve kabul edilebilir eğim sınırı İP2’de belirlenecektir.
2. Eldiven kontrolü: Öne, arkaya, sola, sağa eğim ve nötr konumun sırasıyla ileri, geri, sola dön, sağa dön ve dur komutuna dönüştürülmesi sağlanacaktır. Her komut için en az 10 deneme yapılarak doğru algılama ve tepki süresi kaydedilecektir. Komuttan hareket referansının güncellenmesine kadar geçen süre en fazla 2 saniye hedeflenecektir.
3. Bağlantı kaybı: Son geçerli eldiven paketinden itibaren en fazla 2 saniye içinde kayıp algılanarak hareket referansı sıfırlanacaktır. Denge kontrolü, robot denetlenebilir eğim aralığındayken çalışmayı sürdürecektir. Telefon bağlantısının kesilmesi temel kontrol döngüsünü durdurmayacaktır.
4. Taşıma: İlaç kutusunu temsil eden bir deneme nesnesi sabit bir taşıma alanında, kaymadan veya düşmeden taşınacaktır. Önerilen test, tanımlanmış 3 metrelik düz parkurda üç başarılı taşıma denemesidir. Yük kapasitesi tork, ağırlık merkezi ve denge testleriyle belirlenecektir.
5. Şarj istasyonu: Robotun tanımlı IR algılama bölgesinden istasyona son yaklaşımı, hizalanması ve güvenli temas sonrası şarja geçmesi hedeflenecektir. Önerilen kabul ölçütü 10 denemede en az 8 başarılı yerleşmedir. Tüm evde haritalama ve istasyon arama bu hedefe dahil değildir.
6. Mobil izleme: Uygulamada bağlantı durumu, robot eğimi, hareket komutu, batarya durumu ve şarj modu görüntülenecek; zaman damgalı oturum kayıtları raporlanacaktır. Ölçüm altyapısının desteklediği batarya bilgisi gösterilecek, doğrulanmamış yüzde değeri kullanılmayacaktır.
Kapsam ve sınırlar
Başarı ölçütleri tasarım hedefidir; tamamlanmış test sonucu değildir. Sayısal denge, taşıma ve yerleşme testleri ekip ve danışmanla kesinleştirilecek önerilerdir. Robotik kol, otomatik ilaç verme, hasta kimlik doğrulama ve klinik kullanım bu prototipin kapsamına alınmamıştır. Kamera tabanlı takip/ölçüm ile değiştirilemez raporlama, temel sistem tamamlandıktan sonra ayrıca değerlendirilecek geliştirme başlıklarıdır.'''
write(d.tables[2].cell(0,0),objectives)

method='''İP1 ve İP2 — Gereksinimler ve fizibilite
Ev içi kullanım senaryosu, taşıma ihtiyacı ve alt sistem arayüzleri tanımlanacaktır. Motor ve sürücü, tekerlek çapı, batarya/BMS, şarj devresi, gövde ve yük kapasitesi; tork, akım, ağırlık merkezi, parça bulunabilirliği ve maliyet birlikte değerlendirilerek seçilecektir. Eldiven ve robotta ayrı ESP32 kullanılacaktır. Eldiven MPU6050, LiPo, USB-C şarj modülü, 3,3 V regülatör, kalibrasyon butonu, LED ve açma/kapama anahtarı içerecektir. Mevcut ön çalışma kavramsal mimari ve işlev seçimidir; ayrıntılı devre, kesin malzeme listesi ve deneysel fizibilite İP2’de tamamlanacaktır.
İP3 — Mekanik ve elektronik prototip
İki tahrikli tekerlek, düşük ağırlık merkezli gövde ve sabit taşıma alanı kurulacaktır. Sensörler, motor sürücüleri ve güç dağıtımı birleştirilecek; motor akımlarının kontrol elektroniği üzerindeki etkisi incelenecektir. Kablo sabitleme, koruma, bakım erişimi ve modüler parça değişimi gözetilecektir. İlk denemeler devrilmeyi sınırlayan destekli bir düzenekte yapılacaktır.
İP4 — Denge kontrolü
MPU6050 ölçümlerinden eğim kestirimi yapılacak; filtre yöntemi ve örnekleme süresi deneyle seçilecektir. Başlangıç denetleyicisi PID olacaktır. Önce eldivensiz sabit denge, sonra sınırlandırılmış hız ve dönüş referansları doğrulanacaktır. Katsayılar, çıkış doyumu ve düşme sınırları test kayıtlarıyla ayarlanacaktır. Dur komutu tahrik enerjisini doğrudan kesmeyecek; hareket referansını sıfırlayacaktır. Kontrol edilemeyen düşme veya elektriksel hata durumları için ayrı koruma davranışı tanımlanacaktır.
İP5 — GestureArm ve kablosuz komutlar
Nötr el konumu kalibre edilecek, beş komut için açı eşikleri ve kararsız geçişleri azaltan ölü bölge belirlenecektir. Flex sensörü kullanılmayacaktır. Komutlar ESP-NOW ile doğrudan robota gönderilecek; paket sıra bilgisi, geçerlilik kontrolü ve zaman aşımı uygulanacaktır. Bağlantı kaybında hareket referansı sıfırlanırken denge döngüsü sürdürülecektir. ESP-NOW ve Wi-Fi’nin aynı donanımdaki kanal/çalışma düzeni birlikte test edilecektir.
İP6 — IR şarj ve mobil uygulama
IR verici/alıcı yerleşimiyle tanımlı yaklaşım bölgesinde hizalama yapılacaktır. İstasyon, robotu şarj sırasında mekanik olarak kararlı tutacak şekilde tasarlanacak; temas doğrulaması ve uygun şarj elektroniği sağlandıktan sonra şarj başlatılacaktır. Elektromıknatıs ve kablosuz şarj zorunlu değildir. Uygulama Wi-Fi üzerinden telemetri, oturum kaydı ve rapor sunacaktır; kamera ve kayıt bütünlüğü seçenekleri fizibiliteye bağlıdır. Gereksiz kişisel veya sağlık verisi toplanmayacaktır.
İP7 — Entegrasyon ve doğrulama
Denge, beş komut, bağlantı kesilmesi, taşıma, istasyona yerleşme ve telemetri ayrı ayrı ve birlikte sınanacaktır. Önerilen ölçütler amaç ve hedefler bölümündeki senaryolara bağlanacaktır. Her testte sürüm, koşul, yük, ölçüm ve başarısızlık nedeni kaydedilecek; düzeltmeler yeniden test edilecektir. İnsanla kullanım öncesinde masaüstü ve kontrollü alan testleri tamamlanacaktır. Son çıktılar çalışan prototip, malzeme listesi, devre/bağlantı çizimleri, yazılım, test kayıtları ve sonuç raporu olacaktır.'''
write(d.tables[3].cell(0,0),method)

# Separate form sections to prevent narrative cells splitting at arbitrary points.
for idx in [14,20,26]: P[idx].paragraph_format.page_break_before=True
# Remove surplus empty layout paragraphs, preserving first-page logo and spacing.
for idx in [7,9,11,12,13,15,16,18,19,21,23,24,25,27,29,31]:
    p=P[idx]
    if not p.text.strip() and not p._p.xpath('.//w:drawing|.//w:pict'):
        p._p.getparent().remove(p._p)
# Shorten reference-only prompts to preserve legibility while retaining purpose.
for idx,text in [(10,'Projenin yöntemi, yönetimi ve gerçekçi tasarım kısıtları aşağıda özetlenmiştir.'),(17,'Amaç, ölçülebilir hedefler ve kapsam sınırları aşağıda sunulmuştur.'),(22,'Yöntem, yedi iş paketiyle ilişkilendirilerek aşağıda açıklanmıştır.'),(28,'İş planı 14 hafta ve final haftası için hazırlanmıştır. Aşağıdaki görev dağılımı öneridir; ekip ve danışmanla kesinleştirilecektir.')]:
    p=P[idx]; p.clear(); r=p.add_run(text);r.font.name='Arial';r.font.size=Pt(10)
    p.paragraph_format.space_after=Pt(6)

schedule=d.tables[4]
jobs=[('1','Gereksi-\nnimler','Mimari ve\nkapsam','Tüm ekip',1,2),('2','Bileşen\nseçimi','Fizibilite\nve BOM','MMG, AY,\nSD, NA',2,4),('3','Prototip','Gövde ve\ndevre','MMG, SD,\nAY, HNÖ',4,7),('4','Denge','PID ve\ntestler','NA, EE,\nMMG',5,9),('5','Eldiven','Eldiven ve\nESP-NOW','AY, SD,\nNA, EE',7,10),('6','Şarj ve\nuygulama','IR, güç ve\ntelemetri','MMG, AY,\nEE, HNÖ',9,12),('7','Bütün-\nleştirme','Test ve\nrapor','Tüm ekip',11,14)]
for rowidx,(no,name,desc,who,start,end) in enumerate(jobs,2):
    for col,txt in enumerate([no,name,desc,who]+['×' if start<=w<=end else '' for w in range(1,15)]+['×' if no=='7' else '']):
        c=schedule.cell(rowidx,col); write(c,txt,size=10)
        for p in c.paragraphs:
            p.paragraph_format.space_before=Pt(2);p.paragraph_format.space_after=Pt(2)
            if col==0 or col>=4: p.alignment=WD_ALIGN_PARAGRAPH.CENTER
        if col>=4:
            for e in c._tc.xpath('./w:tcPr/w:tcMar/w:left|./w:tcPr/w:tcMar/w:right'): e.set(qn('w:w'),'0')
# Header rows repeat as a unit when needed.
for row in list(schedule.rows)[:2]:
    pr=row._tr.get_or_add_trPr(); h=OxmlElement('w:tblHeader'); pr.append(h)
anchor=schedule._tbl
notes=[
'Kısaltmalar: EE: Emre Erçin; HNÖ: Havva Nur Özkızmaz; SD: Samet Demircioğlu; MMG: Muhammed Murat Gürbüz; NA: Nisa Akbaba; AY: Ahmet Yurdakul. × işareti ilgili haftadaki çalışmayı gösterir. Haftalar ders takvimine göre eşleştirilecektir.',
'Önerilen disiplin sorumlulukları: ELM güç, batarya ve şarj; KOM denge ve hareket kontrolü; EHM sensör, gömülü elektronik ve haberleşme; BLM yazılım entegrasyonu, mobil uygulama ve kayıt; BME kullanım senaryosu, taşıma ergonomisi ve kullanıcı güvenliği değerlendirmesini üstlenecektir. Mekanik tasarım ve sistem testleri ortak yürütülecektir.',
'Kilometre taşları: 2. hafta gereksinim/mimari; 4. hafta malzeme listesi ve fizibilite; 7. hafta ilk prototip; 9. hafta eldivensiz denge doğrulaması; 10. hafta eldivenli hareket; 12. hafta şarj ve uygulama alt sistemleri; 14. hafta bütünleşik test; final haftası gösterim ve rapor. Alt sistem geliştirmeleri paralel ilerleyebilir; hareketli entegrasyon denge doğrulamasına bağlıdır.',
'İzleme ve risk yönetimi: Haftalık toplantıda iş paketi çıktıları, açık sorunlar ve sonraki adımlar kaydedilecektir. Parça gecikmesinde eşdeğer bileşen; denge sorunu halinde destekli düzenek ve düşük hız; IR hizalama sorunu halinde daraltılmış yaklaşım bölgesi kullanılacaktır. Şarj güvenliği doğrulanmadan enerjili şarj denemesi yapılmayacaktır. Kapsam değişiklikleri ekip ve danışmanla kararlaştırılacaktır.'
]
for txt in notes: anchor=para_after(anchor,txt)
# Prevent split rows for identity, summary, and the schedule. Narrative can flow if necessary.
for t in [meta,d.tables[1],schedule]:
    for row in t.rows:
        pr=row._tr.get_or_add_trPr(); e=OxmlElement('w:cantSplit'); pr.append(e)
for table in [d.tables[2],d.tables[3]]:
    for para in table.cell(0,0).paragraphs:
        if para.text in ['Amaç','Ölçülebilir hedefler','Kapsam ve sınırlar'] or para.text.startswith(('İP1 ve İP2 —','İP3 —','İP4 —','İP5 —','İP6 —','İP7 —')):
            for run in para.runs: run.bold=True
# Save only document.xml to retain every other package component byte for byte.
buf=io.BytesIO(); d.save(buf)
new=ZipFile(buf).read('word/document.xml')
out=Path('outputs/CDTP_Proje_Yonetim_Plani_Taslak.docx')
out.parent.mkdir(parents=True, exist_ok=True)
with ZipFile(base) as zi, ZipFile(out,'w',ZIP_DEFLATED) as zo:
    for info in zi.infolist(): zo.writestr(info,new if info.filename=='word/document.xml' else zi.read(info.filename))
with ZipFile(out) as z:
    original=json.loads(Path('work/package-inventory.json').read_text())
    changed=[n for n,h in original.items() if hashlib.sha256(z.read(n)).hexdigest()!=h]
assert changed==['word/document.xml'],changed
print('Saved',out.resolve(),'changed parts:',changed,'summary words:',len(summary.split()))
Path('work/artifact.md').write_text(Path('work/artifact.md').read_text(encoding='utf-8')+'\nUser clarification: six students, two-wheel home patient-support robot; GestureArm glove is command source, not robot arm. Add cloned sixth team row before advisor. Filled source prompts shortened, page breaks added for legibility. Acceptance targets beyond user supplied 2-second limits explicitly marked proposed.\n',encoding='utf-8')

