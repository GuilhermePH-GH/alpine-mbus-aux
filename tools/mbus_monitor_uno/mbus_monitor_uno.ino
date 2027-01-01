/*
 * mbus_monitor_uno.ino - Monitor de M-Bus (Alpine) para Arduino Uno R3
 *
 * So escuta: nunca transmite no barramento. Mostra cada quadro decodificado
 * no Monitor Serial, a 115200 baud.
 *
 * ATENCAO: o barramento tem cerca de 12 V. NAO ligue o pino 1 do DIN direto
 * ao Arduino. Use o estagio com transistor:
 *
 *   DIN 1 (BUS) --[150k]-- base de um BC337    emissor -- GND
 *   coletor -- pino digital 2 do Uno, com 10k do coletor para +5 V
 *   DIN 8 (GND) -- GND do Uno
 *
 * Se o ATtiny85 ja estiver montado, esse estagio ja existe (Q2): ligue o
 * digital 2 do Uno ao pino 7 do ATtiny85 e una apenas os GNDs.
 *
 * Nesse ponto o sinal e invertido: nivel alto = barramento em nivel baixo.
 *
 * Comando: envie "p" para ligar/desligar a lista de pulsos em CSV.
 *
 * Protocolo: github.com/picohari/atmega128_alpine-mbus-emulator e
 * www.hohensohn.info/mbus. Licenca: GPL-3.0
 */

const uint8_t PINO_BUS = 2;            // precisa ser 2 ou 3 (interrupcao)

const uint16_t LIMIAR_US  = 1200;      // abaixo: "0"; a partir daqui: "1"
const uint16_t PULSO_MIN  = 300;
const uint16_t PULSO_MAX  = 2600;
const uint16_t FIM_QUADRO = 3400;      // linha livre por 3,4 ms = fim

const uint8_t MAX_BITS = 72;           // 18 nibbles
const uint8_t FILA     = 64;           // potencia de 2

volatile uint32_t filaInicio[FILA];
volatile uint16_t filaLargura[FILA];
volatile uint8_t  filaEntra = 0;
volatile uint8_t  filaPerdidos = 0;
volatile uint8_t filaSai = 0;

uint16_t larguras[MAX_BITS];
uint8_t  nBits = 0;
bool     excesso = false;
uint32_t inicioQuadro = 0;
uint32_t fimPulso = 0;
bool     mostrarPulsos = false;

void aoMudar() {
  static uint32_t inicio = 0;
  static bool emPulso = false;
  uint32_t agora = micros();

  if (digitalRead(PINO_BUS)) {         // barramento desceu
    inicio = agora;
    emPulso = true;
  } else if (emPulso) {                // barramento subiu
    emPulso = false;
    uint8_t prox = (filaEntra + 1) & (FILA - 1);
    if (prox == filaSai) { filaPerdidos++; return; }
    uint32_t d = agora - inicio;
    filaInicio[filaEntra] = inicio;
    filaLargura[filaEntra] = d > 65535UL ? 65535U : (uint16_t)d;
    filaEntra = prox;
  }
}

// Compara o inicio do quadro (em hexadecimal) com um prefixo
bool comeca(const char *s, const char *prefixo) {
  while (*prefixo) if (*s++ != *prefixo++) return false;
  return true;
}

void descreve(const char *q, uint8_t n) {
  if (n == 3 && comeca(q, "18"))        Serial.print(F("ping"));
  else if (n == 3 && comeca(q, "98"))   Serial.print(F("resposta ao ping"));
  else if (n == 3 && comeca(q, "19"))   Serial.print(F("pedido de status"));
  else if (n == 6 && comeca(q, "11101")) Serial.print(F("play"));
  else if (n == 6 && comeca(q, "11102")) Serial.print(F("pausa"));
  else if (n == 6 && comeca(q, "11109")) Serial.print(F("avanco rapido"));
  else if (n == 6 && comeca(q, "11105")) Serial.print(F("retrocesso rapido"));
  else if (n == 6 && comeca(q, "1114"))  Serial.print(F("parar ou desligar"));
  else if (n == 6 && comeca(q, "1118"))  Serial.print(F("retomar"));
  else if (n == 9 && comeca(q, "1130A")) Serial.print(F("proxima aleatoria"));
  else if (n == 9 && comeca(q, "1130B")) Serial.print(F("anterior aleatoria"));
  else if (n == 9 && comeca(q, "113")) {
    Serial.print(F("selecionar disco ")); Serial.print(q[3]);
    Serial.print(F(" faixa ")); Serial.print(q[4]); Serial.print(q[5]);
  }
  else if (n == 9 && comeca(q, "114")) {
    Serial.print(q[3] == '4' ? F("REPEAT") : q[3] == '8' ? F("REPEAT ALL") : F("repeat desligado"));
    Serial.print(q[4] == '2' ? F(", M.I.X.") : q[4] == '8' ? F(", SCAN") : F(", mix desligado"));
  }
  else if (comeca(q, "9F"))             Serial.print(F("confirmacao"));
  else if (comeca(q, "9B"))             Serial.print(F("trocando disco ou faixa"));
  else if (comeca(q, "9C"))             Serial.print(F("dados do disco"));
  else if (n == 16 && comeca(q, "99")) {
    Serial.print(q[2] == '4' ? F("tocando") : q[2] == '3' ? F("pausado")
               : q[2] == '2' ? F("parado")  : F("estado desconhecido"));
    Serial.print(F(" faixa ")); Serial.print(q[3]); Serial.print(q[4]);
    Serial.print(' ');
    Serial.print(q[7]); Serial.print(q[8]); Serial.print(':');
    Serial.print(q[9]); Serial.print(q[10]);
  }
  else Serial.print(F("DESCONHECIDO - anote este quadro"));
}

void fechaQuadro() {
  char q[MAX_BITS / 4 + 1];
  uint8_t n = nBits / 4, x = 0, ultimo = 0;
  bool larguraRuim = false;

  for (uint8_t i = 0; i < nBits; i++)
    if (larguras[i] < PULSO_MIN || larguras[i] > PULSO_MAX) larguraRuim = true;

  for (uint8_t i = 0; i < n; i++) {
    uint8_t v = 0;
    for (uint8_t j = 0; j < 4; j++)
      v = (v << 1) | (larguras[i * 4 + j] >= LIMIAR_US ? 1 : 0);
    q[i] = v < 10 ? '0' + v : 'A' + v - 10;
    if (i + 1 < n) x ^= v;
    ultimo = v;
  }
  q[n] = 0;

  Serial.print(inicioQuadro / 1000.0, 1);
  Serial.print(F(" ms\t"));
  Serial.print(n && q[0] == '1' ? F("RADIO  ") : n && q[0] == '9' ? F("CHANGER") : F("?      "));
  Serial.print('\t'); Serial.print(q); Serial.print('\t');

  if (excesso)              Serial.print(F("ERRO: quadro longo demais"));
  else if (larguraRuim)     Serial.print(F("ERRO: pulso fora da faixa"));
  else if (nBits % 4)       { Serial.print(F("ERRO: bits incompletos: ")); Serial.print(nBits); }
  else if (n < 3)           Serial.print(F("ERRO: quadro curto"));
  else if (((x + 1) & 0x0F) != ultimo) Serial.print(F("ERRO: checksum"));
  else                      { Serial.print(F("OK\t")); descreve(q, n); }
  Serial.println();

  if (mostrarPulsos) {
    Serial.print(F("larguras_us"));
    for (uint8_t i = 0; i < nBits; i++) { Serial.print(','); Serial.print(larguras[i]); }
    Serial.println();
  }
  nBits = 0;
  excesso = false;
}

void setup() {
  Serial.begin(115200);
  pinMode(PINO_BUS, INPUT);
  Serial.println(F("Monitor M-Bus pronto. Envie p para ver os pulsos."));
  if (digitalRead(PINO_BUS))
    Serial.println(F("AVISO: barramento em nivel baixo. Radio sem energia ou BUS desligado?"));
  attachInterrupt(digitalPinToInterrupt(PINO_BUS), aoMudar, CHANGE);
}

void loop() {
  if (Serial.available() && Serial.read() == 'p') {
    mostrarPulsos = !mostrarPulsos;
    Serial.println(mostrarPulsos ? F("Pulsos: ligado") : F("Pulsos: desligado"));
  }

  if (filaSai != filaEntra) {
    uint32_t ini = filaInicio[filaSai];
    uint16_t larg = filaLargura[filaSai];
    filaSai = (filaSai + 1) & (FILA - 1);

    if (nBits && ini - fimPulso > FIM_QUADRO) fechaQuadro();
    if (!nBits) inicioQuadro = ini;
    if (nBits < MAX_BITS) larguras[nBits++] = larg; else excesso = true;
    fimPulso = ini + larg;
  } else if (nBits && !digitalRead(PINO_BUS)
             && micros() - fimPulso > FIM_QUADRO + 500 && filaSai == filaEntra) {
    fechaQuadro();
  }

  if (filaPerdidos) {
    filaPerdidos = 0;
    Serial.println(F("AVISO: pulsos perdidos"));
  }
}
