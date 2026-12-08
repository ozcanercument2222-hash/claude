#!/usr/bin/env python3
"""Harf Avı data: the sentence bank and, for every word in it, the pool of misspelled decoys.

    python3 tools/harfavi.py <common-words.txt>

writes the block between "// HA-DATA-BEGIN" and "// HA-DATA-END" in Sources/ArucadApp.swift.

<common-words.txt> is a list of common English words, one per line (we used google-10000-english-no-swears.txt
from github.com/first20hours/google-10000-english). A decoy must not be a real common word (for "are", "ear" and
"era" would be correct spellings too) and must not contain a rude English or Turkish word. The pools are built here,
not in the app, so the app ships no word list and every decoy can be reviewed in the generated block.

Each word gets two pools:
  near: one swap of two letters (adjacent first), and for short words a doubled or look-alike letter (l/i, m/n …)
  far:  a shuffle that moves most letters
The game mixes them by level: A1 mostly far (easy to rule out), B2 mostly near (one swapped pair to spot).
"""
import hashlib
import itertools
import json
import math
import random
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SWIFT = ROOT / 'Sources' / 'ArucadApp.swift'

# [level, English, Turkish]. Full forms only (no contractions or digits), words of at most 12 letters.
SENTENCES = [
    # A1
    ('A1', 'How old are you?', 'Kaç yaşındasın?'),
    ('A1', 'What is your name?', 'Adın ne?'),
    ('A1', 'Where are you from?', 'Nerelisin?'),
    ('A1', 'I live in a big city.', 'Büyük bir şehirde yaşıyorum.'),
    ('A1', 'My sister likes cats.', 'Kız kardeşim kedileri sever.'),
    ('A1', 'We have English on Monday.', 'Pazartesi İngilizce dersimiz var.'),
    ('A1', 'Can you swim?', 'Yüzebilir misin?'),
    ('A1', 'This is my new phone.', 'Bu benim yeni telefonum.'),
    ('A1', 'The bus is late again.', 'Otobüs yine gecikti.'),
    ('A1', 'I drink tea every morning.', 'Her sabah çay içerim.'),
    ('A1', 'Open your books, please.', 'Lütfen kitaplarınızı açın.'),
    ('A1', 'She is my best friend.', 'O benim en iyi arkadaşım.'),
    ('A1', 'What time is it?', 'Saat kaç?'),
    ('A1', 'I do not like rainy days.', 'Yağmurlu günleri sevmem.'),
    ('A1', 'There is a cat under the table.', 'Masanın altında bir kedi var.'),
    ('A1', 'My father works in a hospital.', 'Babam bir hastanede çalışıyor.'),
    ('A1', 'Do you have a brother?', 'Erkek kardeşin var mı?'),
    ('A1', 'The shop opens at nine.', 'Dükkân dokuzda açılıyor.'),
    ('A1', 'We play football after school.', 'Okuldan sonra futbol oynarız.'),
    ('A1', 'How much is this bag?', 'Bu çanta ne kadar?'),
    ('A1', 'I am hungry and tired.', 'Açım ve yorgunum.'),
    ('A1', 'Her eyes are green.', 'Onun gözleri yeşil.'),
    ('A1', 'We can go to the park.', 'Parka gidebiliriz.'),
    ('A1', 'Where is the station?', 'İstasyon nerede?'),
    ('A1', 'My room is small but nice.', 'Odam küçük ama güzel.'),
    ('A1', 'He gets up at seven.', 'Saat yedide kalkar.'),
    ('A1', 'I love my family.', 'Ailemi seviyorum.'),
    ('A1', 'It is cold today.', 'Bugün hava soğuk.'),
    ('A1', 'Please close the window.', 'Lütfen pencereyi kapat.'),
    ('A1', 'What food do you like?', 'Hangi yemekleri seversin?'),
    # A2
    ('A2', 'I went to the cinema yesterday.', 'Dün sinemaya gittim.'),
    ('A2', 'She is reading a book now.', 'Şu anda kitap okuyor.'),
    ('A2', 'We are going to visit our grandparents.', 'Büyükanne ve büyükbabamızı ziyaret edeceğiz.'),
    ('A2', 'My brother is taller than me.', 'Erkek kardeşim benden uzun.'),
    ('A2', 'You should drink more water.', 'Daha çok su içmelisin.'),
    ('A2', 'What did you do last weekend?', 'Geçen hafta sonu ne yaptın?'),
    ('A2', 'It was a very long journey.', 'Çok uzun bir yolculuktu.'),
    ('A2', 'I have never seen the sea.', 'Denizi hiç görmedim.'),
    ('A2', 'Can you help me with my homework?', 'Ödevime yardım edebilir misin?'),
    ('A2', 'The museum is closed on Mondays.', 'Müze pazartesileri kapalıdır.'),
    ('A2', 'He was born in a small village.', 'Küçük bir köyde doğdu.'),
    ('A2', 'We must wear a uniform at school.', 'Okulda üniforma giymek zorundayız.'),
    ('A2', 'How often do you go swimming?', 'Ne sıklıkla yüzmeye gidersin?'),
    ('A2', 'This is the best pizza in town.', 'Bu, şehirdeki en iyi pizza.'),
    ('A2', 'I am looking for my keys.', 'Anahtarlarımı arıyorum.'),
    ('A2', 'They moved to a new house last year.', 'Geçen yıl yeni bir eve taşındılar.'),
    ('A2', 'Would you like some coffee?', 'Biraz kahve ister misin?'),
    ('A2', 'The train leaves in ten minutes.', 'Tren on dakika sonra kalkıyor.'),
    ('A2', 'My phone is cheaper than yours.', 'Benim telefonum seninkinden ucuz.'),
    ('A2', 'She did not come to the party.', 'Partiye gelmedi.'),
    ('A2', 'I usually walk to school.', 'Okula genellikle yürüyerek giderim.'),
    ('A2', 'What are you going to wear tonight?', 'Bu akşam ne giyeceksin?'),
    ('A2', 'There were many people at the concert.', 'Konserde çok insan vardı.'),
    ('A2', 'Turn left at the traffic lights.', 'Trafik ışıklarından sola dön.'),
    ('A2', 'I forgot my umbrella at home.', 'Şemsiyemi evde unuttum.'),
    ('A2', 'We had dinner at a nice restaurant.', 'Güzel bir restoranda akşam yemeği yedik.'),
    ('A2', 'Is there a bank near here?', 'Buralarda banka var mı?'),
    ('A2', 'My grandmother makes delicious cakes.', 'Büyükannem çok lezzetli kekler yapar.'),
    ('A2', 'You must not use your phone in class.', 'Derste telefonunu kullanmamalısın.'),
    ('A2', 'It is raining, so take a coat.', 'Yağmur yağıyor, yanına mont al.'),
    # B1
    ('B1', 'I have lived here for five years.', 'Beş yıldır burada yaşıyorum.'),
    ('B1', 'If it rains, we will stay at home.', 'Yağmur yağarsa evde kalacağız.'),
    ('B1', 'She was cooking when the phone rang.', 'Telefon çaldığında yemek yapıyordu.'),
    ('B1', 'This bridge was built two hundred years ago.', 'Bu köprü iki yüz yıl önce yapıldı.'),
    ('B1', 'I used to play the piano as a child.', 'Çocukken piyano çalardım.'),
    ('B1', 'Have you ever eaten Japanese food?', 'Hiç Japon yemeği yedin mi?'),
    ('B1', 'The man who lives next door is a doctor.', 'Yan dairede oturan adam doktor.'),
    ('B1', 'If I had more time, I would travel more.', 'Daha çok zamanım olsa daha çok seyahat ederdim.'),
    ('B1', 'We have just finished our project.', 'Projemizi az önce bitirdik.'),
    ('B1', 'The film was more boring than I expected.', 'Film beklediğimden daha sıkıcıydı.'),
    ('B1', 'You do not need to bring anything.', 'Bir şey getirmene gerek yok.'),
    ('B1', 'He has been working here since last summer.', 'Geçen yazdan beri burada çalışıyor.'),
    ('B1', 'English is spoken in many countries.', 'İngilizce birçok ülkede konuşulur.'),
    ('B1', 'I am not sure where she lives.', 'Nerede yaşadığından emin değilim.'),
    ('B1', 'My parents let me stay up late.', 'Ailem geç saate kadar oturmama izin veriyor.'),
    ('B1', 'The book that you gave me was great.', 'Bana verdiğin kitap harikaydı.'),
    ('B1', 'We were walking home when it started to snow.', 'Kar yağmaya başladığında eve yürüyorduk.'),
    ('B1', 'You should have told me earlier.', 'Bana daha önce söylemeliydin.'),
    ('B1', 'How long have you been learning English?', 'Ne zamandır İngilizce öğreniyorsun?'),
    ('B1', 'I would rather stay at home tonight.', 'Bu akşam evde kalmayı tercih ederim.'),
    ('B1', 'Unless you hurry, you will miss the bus.', 'Acele etmezsen otobüsü kaçıracaksın.'),
    ('B1', 'The tickets were sold out in an hour.', 'Biletler bir saatte tükendi.'),
    ('B1', 'She asked me if I could help her.', 'Ona yardım edip edemeyeceğimi sordu.'),
    ('B1', 'It is the most interesting place I have visited.', 'Gezdiğim en ilginç yer burası.'),
    ('B1', 'We took a taxi because it was late.', 'Geç olduğu için taksiye bindik.'),
    ('B1', 'I am looking forward to seeing you.', 'Seni görmeyi dört gözle bekliyorum.'),
    ('B1', 'Smoking is not allowed in this building.', 'Bu binada sigara içmek yasak.'),
    ('B1', 'He told me that he was feeling tired.', 'Bana yorgun hissettiğini söyledi.'),
    ('B1', 'Could you tell me where the station is?', 'İstasyonun nerede olduğunu söyler misiniz?'),
    ('B1', 'Although it was cold, we went swimming.', 'Hava soğuk olmasına rağmen yüzmeye gittik.'),
    # B2
    ('B2', 'If I had known, I would have called you.', 'Bilseydim seni arardım.'),
    ('B2', 'The report must be finished by Friday.', 'Raporun cumaya kadar bitirilmesi gerekiyor.'),
    ('B2', 'She must have forgotten about the meeting.', 'Toplantıyı unutmuş olmalı.'),
    ('B2', 'I wish I had studied harder at school.', 'Keşke okulda daha çok çalışsaydım.'),
    ('B2', 'Despite the heavy traffic, we arrived on time.', 'Yoğun trafiğe rağmen zamanında vardık.'),
    ('B2', 'A new hospital is being built near the river.', 'Nehrin yakınına yeni bir hastane yapılıyor.'),
    ('B2', 'He denied having taken the money.', 'Parayı aldığını inkâr etti.'),
    ('B2', 'By next year, I will have graduated.', 'Gelecek yıla kadar mezun olmuş olacağım.'),
    ('B2', 'It is high time we made a decision.', 'Artık bir karar vermemizin zamanı geldi.'),
    ('B2', 'Not only did he win, but he also broke the record.', 'Sadece kazanmakla kalmadı, rekoru da kırdı.'),
    ('B2', 'The more you read, the more you learn.', 'Ne kadar çok okursan o kadar çok öğrenirsin.'),
    ('B2', 'She suggested that we should leave early.', 'Erken çıkmamızı önerdi.'),
    ('B2', 'Had I known about the problem, I would have helped.', 'Sorunu bilseydim yardım ederdim.'),
    ('B2', 'The company has been blamed for the delay.', 'Gecikme için şirket suçlandı.'),
    ('B2', 'You had better take an umbrella with you.', 'Yanına bir şemsiye alsan iyi olur.'),
    ('B2', 'Hardly anyone came to the meeting.', 'Toplantıya neredeyse kimse gelmedi.'),
    ('B2', 'He is said to be the best player in the team.', 'Takımın en iyi oyuncusu olduğu söyleniyor.'),
    ('B2', 'I am used to working under pressure.', 'Baskı altında çalışmaya alışkınım.'),
    ('B2', 'They cannot have finished the work already.', 'İşi bu kadar çabuk bitirmiş olamazlar.'),
    ('B2', 'Whatever happens, do not give up.', 'Ne olursa olsun pes etme.'),
    ('B2', 'The article was written by a famous scientist.', 'Makale ünlü bir bilim insanı tarafından yazıldı.'),
    ('B2', 'Had it not been for your help, I would have failed.', 'Yardımın olmasaydı başaramazdım.'),
    ('B2', 'She regretted not taking the job.', 'İşi kabul etmediğine pişman oldu.'),
    ('B2', 'Even though he was exhausted, he kept running.', 'Çok yorgun olmasına rağmen koşmaya devam etti.'),
    ('B2', 'The meeting has been postponed until next week.', 'Toplantı gelecek haftaya ertelendi.'),
    ('B2', 'I would appreciate it if you replied soon.', 'Kısa sürede yanıt verirseniz sevinirim.'),
    ('B2', 'It is worth visiting the old town.', 'Eski şehri gezmeye değer.'),
    ('B2', 'No sooner had we arrived than it started to rain.', 'Varır varmaz yağmur başladı.'),
    ('B2', 'He might have missed the train.', 'Treni kaçırmış olabilir.'),
    ('B2', 'Students are required to wear their badges.', 'Öğrencilerin yaka kartlarını takmaları zorunludur.'),
]

# A decoy may not contain these (English and Turkish rude words, ASCII spellings). Over-blocking costs nothing:
# every word keeps plenty of other decoys.
RUDE_PARTS = ('fuck fuk shit dick cock cunt tit piss porn anal anus nazi rape slut whor bitch nig fag sex cum ass '
              'boob penis vagin puss twat wank dildo jizz homo dyke poop butt crap damn hell suck fart nude '
              'sik amk yarak yarrak orosp amcik ibne kahpe pezev gavat yavsak').split()
RUDE_WORDS = set('gay pee poo wee doo coon spic kike die dead hate ugly fat dumb am aq oc got pic mal'.split())
# The common-word list is full of two-letter abbreviations (si, ma, ni …). Two-letter decoys are checked against
# real two-letter words instead, so short words keep their reversed and look-alike spellings.
REAL2 = set('ad ah am an as at aw ax be by do eh ex go ha he hi hm ho if in is it lo ma me mm my no of oh ok on '
            'or ow ox pa so to uh um up us we ya ye yo'.split())
LOOKALIKE = {'i': 'lj', 'l': 'i', 'j': 'i', 'n': 'mu', 'm': 'n', 'u': 'vn', 'v': 'uy', 'y': 'v', 'b': 'dh',
             'd': 'b', 'p': 'q', 'q': 'p', 'o': 'ae', 'a': 'oe', 'e': 'ac', 'c': 'e', 'h': 'nb', 'g': 'q',
             't': 'f', 'f': 't', 'r': 'n', 's': 'z', 'z': 's', 'w': 'v', 'k': 'h', 'x': 'k'}
POOL = 5        # decoys kept per pool


def words_of(sentence):
    return [w.lower() for w in re.findall(r'[A-Za-z]+', sentence)]


def bad(d, word, common):
    real = d in REAL2 if len(d) == 2 else d in common
    return d == word or real or d in RUDE_WORDS or any(p in d for p in RUDE_PARTS)


def pools(word, common):
    rnd = random.Random(int(hashlib.sha1(word.encode()).hexdigest()[:8], 16))
    n = len(word)
    near = []
    for i in range(n - 1):                                   # one adjacent swap
        near.append(word[:i] + word[i + 1] + word[i] + word[i + 2:])
    swaps = []
    for i in range(n):                                       # one swap of two letters further apart
        for j in range(i + 2, n):
            d = list(word)
            d[i], d[j] = d[j], d[i]
            swaps.append(''.join(d))
    rnd.shuffle(swaps)
    near += swaps
    if n <= 3:                                               # short words have few anagrams: misspell them
        for i, c in enumerate(word):
            if n == 2:                                       # look-alike letters only where nothing else is left
                near += [word[:i] + s + word[i + 1:] for s in LOOKALIKE.get(c, '')]
            near.append(word[:i] + c + word[i:])
    need = max(2, math.ceil(0.6 * n))                        # "far": most letters move
    if n <= 7:
        cands = sorted(set(''.join(p) for p in itertools.permutations(word)))
        rnd.shuffle(cands)
    else:
        cands = []
        for _ in range(3000):
            p = list(word)
            rnd.shuffle(p)
            cands.append(''.join(p))
    far = [p for p in cands if sum(a != b for a, b in zip(p, word)) >= need]

    def clean(lst, taken):
        out = []
        for d in lst:
            if d not in taken and not bad(d, word, common):
                taken.add(d)
                out.append(d)
            if len(out) == POOL:
                break
        return out
    taken = set()
    nr = clean(near, taken)
    fr = clean(far, taken)
    return nr, fr


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    common = {w.strip().lower() for w in open(sys.argv[1], encoding='utf-8') if w.strip()}
    for _, en, _ in SENTENCES:
        common.update(words_of(en))
        assert not re.search(r"[0-9'-]", en), en
        assert max(len(w) for w in words_of(en)) <= 12, en
    vocab = sorted({w for _, en, _ in SENTENCES for w in words_of(en) if len(w) >= 2})
    data, thin = {}, []
    for w in vocab:
        nr, fr = pools(w, common)
        if len(nr) + len(fr) < 4:
            thin.append((w, nr, fr))
        assert nr or fr, w
        data[w] = ' '.join(nr) + '|' + ' '.join(fr)
    sents = json.dumps([list(s) for s in SENTENCES], ensure_ascii=False, separators=(',', ':'))
    dec = json.dumps(data, ensure_ascii=False, separators=(',', ':'))
    block = ('// HA-DATA-BEGIN (tools/harfavi.py üretir; elle düzenleme)\n'
             f'const HA_S={sents};\n'
             f'const HA_D={dec};\n'
             '// HA-DATA-END')
    src = SWIFT.read_text(encoding='utf-8')
    a, b = src.find('// HA-DATA-BEGIN'), src.find('// HA-DATA-END')
    if a < 0 or b < 0:
        sys.exit('markers not found in ' + str(SWIFT))
    src = src[:a] + block + src[b + len('// HA-DATA-END'):]
    SWIFT.write_text(src, encoding='utf-8')
    per = {lv: sum(1 for s in SENTENCES if s[0] == lv) for lv in ('A1', 'A2', 'B1', 'B2')}
    print(f'{len(SENTENCES)} sentences {per}, {len(vocab)} words, block {len(block) / 1024:.1f} KB')
    for w, nr, fr in thin:
        print('few decoys:', w, nr, fr)


if __name__ == '__main__':
    main()
