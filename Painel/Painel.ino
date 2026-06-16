#define F_CPU 16000000UL

// biblioteca base do arduino
#include <Arduino.h>

// bibliotecas para acesso direto aos registradores do atmega328p
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>

// bibliotecas auxiliares
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

// bibliotecas do lcd i2c
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// cria o objeto do lcd i2c
LiquidCrystal_I2C lcd(0x27, 16, 2); // display com 16 colunas e 2 linhas

// ---------------- pinos do sistema ----------------

// teclado matricial:
// linhas: pc0, pc1, pc2, pc3  -> a0, a1, a2, a3
// colunas: pb2, pb3, pb5, pb4 -> d10, d11, d13, d12

// led vermelho conectado no pd6
#define LED_VERMELHO (1 << PD6) // usado para indicar acesso negado e situações de alarme

// led verde conectado no pd5
#define LED_VERDE (1 << PD5) // usado para indicar acesso liberado

// sensor da porta conectado no pd2
#define PORTA (PIND & (1 << PD2)) // high significa porta fechada, low significa porta aberta

// tranca elétrica simulada por led amarelo no pd3
#define TRANCA (1 << PD3)

// sensor pir conectado no pd7
#define SENSOR (PIND & (1 << PD7))

// buzzer conectado no pb0
#define ALARME (1 << PB0)

// led branco (lâmpada) conectado no d9 (pb1), que é a saída oc1a do timer1
#define LUZ_PWM PB1

// tamanho máximo da senha
#define MAX_SENHA 6

// valor do duty cycle da lâmpada quando ela acende
// como o pwm é de 8 bits, o valor vai de 0 a 255
// 200 representa aproximadamente 78% de brilho
#define DUTY_LUZ_ACESA 200

// ---------------- variáveis de estado ----------------

// indica se o usuário digitou a senha correta
bool acesso = false;

// indica se a porta já foi aberta
bool p_aberta = false;

// indica se a pessoa está dentro da sala
bool inside = false;

// evita que a tranca seja acionada várias vezes seguidas
bool tranca_acionada = false;

// controla se a luz está acesa para evitar mensagens repetidas no lcd/serial
bool luz_acesa = false;

// variável ativada pela interrupção externa da porta
volatile bool evento_porta = false;

// contador incrementado pelo timer0 a cada 1 ms
// ele comprova o uso de timer no projeto
volatile unsigned long timer_ms = 0;

// ------------ configuração do teclado matricial ------------

#define LINHAS 4
#define COLUNAS 4

// matriz com os caracteres do teclado 4x4
const char TECLAS_MATRIZ[LINHAS][COLUNAS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};

// referência dos portos usados no teclado:
// 0 = portd
// 1 = portb
// 2 = portc

// linhas do teclado em a0, a1, a2 e a3
const uint8_t PINOS_LINHAS[LINHAS] = {PC0, PC1, PC2, PC3};
const uint8_t PORTO_LINHAS[LINHAS] = {2, 2, 2, 2};

// colunas do teclado em d10, d11, d13 e d12
// pb2 = d10
// pb3 = d11
// pb5 = d13
// pb4 = d12
const uint8_t PINOS_COLUNAS[COLUNAS] = {PB2, PB3, PB5, PB4};
const uint8_t PORTO_COLUNAS[COLUNAS] = {1, 1, 1, 1};

// senha correta do sistema
const char SENHA_CORRETA[] = "428877";

// ----------------- uart -----------------

// inicializa a uart do atmega328p
// a uart é usada para enviar mensagens ao monitor serial
void uart_init(unsigned long baud) {

    // calcula o valor do registrador ubrr para definir o baud rate
    // para f_cpu = 16 MHz e baud = 9600, o valor fica adequado para comunicação 9600 bps
    unsigned int UBRR = (F_CPU / 16 / baud) - 1;

    // ubrr0h recebe a parte alta do valor calculado
    UBRR0H = (unsigned char)(UBRR >> 8);

    // ubrr0l recebe a parte baixa do valor calculado
    UBRR0L = (unsigned char)UBRR;

    // ucsr0b controla habilitação da transmissão e recepção
    // txen0 habilita o transmissor da uart
    // rxen0 habilita o receptor da uart
    UCSR0B = (1 << TXEN0) | (1 << RXEN0);

    // ucsr0c configura o formato da mensagem
    // ucsz01 e ucsz00 em 1 configuram 8 bits de dados
    // como não mexemos em paridade e stop, fica padrão: sem paridade e 1 stop bit
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
}

// transmite um único caractere pela uart
void uart_transmitir_char(char dado) {

    // espera o registrador de transmissão ficar vazio
    // udre0 = 1 indica que o udr0 pode receber um novo caractere
    while (!(UCSR0A & (1 << UDRE0)));

    // coloca o caractere no registrador udr0
    // a partir disso, o hardware da uart transmite o dado
    UDR0 = dado;
}

// transmite uma string inteira pela uart
void uart_transmitir_string(const char *texto) {

    // percorre a string até encontrar o caractere nulo '\0'
    while (*texto) {

        // envia caractere por caractere
        uart_transmitir_char(*texto);
        texto++;
    }
}

// ----------------- lcd -----------------

// mostra duas linhas de texto no lcd 16x2
// essa função foi criada para facilitar o uso do display
void lcd_mostrar(const char *linha1, const char *linha2) {

    // limpa o display
    lcd.clear();

    // coloca o cursor no iní­cio da primeira linha
    lcd.setCursor(0, 0);

    // escreve a primeira mensagem
    lcd.print(linha1);

    // coloca o cursor no iní­cio da segunda linha
    lcd.setCursor(0, 1);

    // escreve a segunda mensagem
    lcd.print(linha2);
}

// ----------------- timer0 -----------------

// configura o timer0 em modo ctc para gerar interrupção a cada 1 ms
// esse timer não controla a lâmpada. ele serve como base de tempo do sistema
void timer0_init_1ms() {

    // wgm01 = 1 configura o timer0 em modo ctc
    // no modo ctc, o timer conta até o valor de ocr0a e depois reinicia
    TCCR0A = (1 << WGM01);

    // cs01 e cs00 configuram prescaler 64
    // clock do timer = 16 mhz / 64 = 250 khz
    TCCR0B = (1 << CS01) | (1 << CS00);

    // ocr0a = 249
    // o timer conta de 0 até 249, totalizando 250 contagens
    // cada contagem vale 4 us
    // 250 * 4 us = 1000 us = 1 ms
    OCR0A = 249;

    // habilita interrupção por comparação com ocr0a
    TIMSK0 |= (1 << OCIE0A);
}

// rotina de interrupção do timer0
// ela é executada automaticamente a cada 1 ms
ISR(TIMER0_COMPA_vect) {
    timer_ms++;
}

// ----------------- pwm com timer1 -----------------

// inicializa o pwm da lâmpada no pino d9
// d9 = pb1 = oc1a, saída pwm controlada pelo timer1
// o timer1 do atmega328p é um timer de 16 bits, mas aqui ele foi configurado no modo fast pwm de 8 bits
// nesse modo, o contador trabalha de 0 até 255, então o brilho da lâmpada é controlado com valores de 0 a 255
// os bits wgm10 e wgm12 selecionam o modo fast pwm de 8 bits
// o registrador ocr1a define o duty cycle, ou seja, quanto maior ocr1a, maior o tempo em nível alto no pino d9
// o bit com1a1 conecta a saída pwm ao pino oc1a quando a luz precisa acender
void pwm_luz_init() {

    // configura d9 como saída
    DDRB |= (1 << LUZ_PWM);

    // configura o timer1 em fast pwm de 8 bits
    // mesmo sendo um timer de 16 bits, o timer1 pode operar com resolução de 8 bits nesse modo
    // inicialmente, o pwm ainda não é conectado ao pino
    TCCR1A = (1 << WGM10);

    // wgm12 completa a seleção do fast pwm de 8 bits
    // cs11 e cs10 configuram prescaler 64
    TCCR1B = (1 << WGM12) | (1 << CS11) | (1 << CS10);

    // ocr1a define o duty cycle do pwm
    // começa em 0 para luz apagada
    OCR1A = 0;

    // garante que o pino d9 comece em nível baixo
    PORTB &= ~(1 << LUZ_PWM);
}

// ajusta o brilho da lâmpada usando pwm
// duty = 0 apaga a luz
// duty entre 1 e 255 define o brilho
void set_luz_pwm(uint8_t duty) {

    if(duty == 0) {

        // quando o duty é zero, desconectamos o pwm do pino oc1a
        // isso evita que o led branco fique levemente aceso
        TCCR1A &= ~(1 << COM1A1);

        // duty zerado
        OCR1A = 0;

        // força d9 em low (nível lógico baixo) para apagar completamente a lâmpada
        PORTB &= ~(1 << LUZ_PWM);

    } else {

        // com1a1 conecta o pwm ao pino oc1a em modo não inversor
        // no modo não inversor:
        // ocr1a maior = led mais aceso
        TCCR1A |= (1 << COM1A1);

        // define o duty cycle
        // como o pwm está em fast pwm de 8 bits, o valor vai de 0 a 255
        OCR1A = duty;
    }
}

// ----------------- interrupção externa -----------------

// configura a interrupção externa int0 no pino d2
// ela detecta mudança no estado da porta
void interrupcao_porta_init() {

    // d2 como entrada
    DDRD &= ~(1 << PD2);

    // isc00 = 1 e isc01 = 0 configuram int0 para qualquer mudança lógica
    // ou seja, interrompe tanto quando a porta abre quanto quando fecha
    EICRA |= (1 << ISC00);
    EICRA &= ~(1 << ISC01);

    // habilita interrupção externa int0
    EIMSK |= (1 << INT0);
}

// rotina de interrupção externa da porta
// não fazemos muita coisa aqui dentro, apenas marcamos o evento
ISR(INT0_vect) {
    evento_porta = true;
}

// ----------------- leitura do teclado -----------------

// faz a varredura do teclado matricial
// uma linha por vez é colocada em low
// depois o código verifica qual coluna também ficou low
char lerTeclado() {
    for(uint8_t l = 0; l < LINHAS; l++) {

        // coloca a linha atual em low
        if(PORTO_LINHAS[l] == 0) {
            PORTD &= ~(1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 1) {
            PORTB &= ~(1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 2) {
            PORTC &= ~(1 << PINOS_LINHAS[l]);
        }

        // pequeno atraso para estabilizar a leitura
        _delay_us(5);

        for(uint8_t c = 0; c < COLUNAS; c++) {
            bool press = false;

            // verifica se a coluna foi puxada para low
            if(PORTO_COLUNAS[c] == 0) {
                if(!(PIND & (1 << PINOS_COLUNAS[c]))) press = true;
            } else if(PORTO_COLUNAS[c] == 1) {
                if(!(PINB & (1 << PINOS_COLUNAS[c]))) press = true;
            } else if(PORTO_COLUNAS[c] == 2) {
                if(!(PINC & (1 << PINOS_COLUNAS[c]))) press = true;
            }

            // se encontrou tecla pressionada, retorna o caractere correspondente
            if(press) {

                // antes de retornar, devolve a linha para high
                if(PORTO_LINHAS[l] == 0) {
                    PORTD |= (1 << PINOS_LINHAS[l]);
                } else if(PORTO_LINHAS[l] == 1) {
                    PORTB |= (1 << PINOS_LINHAS[l]);
                } else if(PORTO_LINHAS[l] == 2) {
                    PORTC |= (1 << PINOS_LINHAS[l]);
                }

                return TECLAS_MATRIZ[l][c];
            }
        }

        // devolve a linha para high antes de testar a próxima
        if(PORTO_LINHAS[l] == 0) {
            PORTD |= (1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 1) {
            PORTB |= (1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 2) {
            PORTC |= (1 << PINOS_LINHAS[l]);
        }
    }

    // se nenhuma tecla foi pressionada, retorna 0
    return 0;
}

// ---------------- lógica dos leds -----------------

// pisca led verde ou vermelho
// led = 0 pisca o verde
// led = 1 pisca o vermelho
void piscar_leds(uint8_t led) {
    for(int k = 0; k < 2; k++) {

        if(led == 0) {
            PORTD |= LED_VERDE;
        } else {
            PORTD |= LED_VERMELHO;
        }

        _delay_ms(250);

        if(led == 0) {
            PORTD &= ~LED_VERDE;
        } else {
            PORTD &= ~LED_VERMELHO;
        }

        _delay_ms(250);
    }
}

// ---------------- função de alarme ----------------

// o alarme é usado somente em situação indevida
// ele toca o buzzer e pisca o led vermelho
// a luz branca não é usada aqui, pois ela representa a lâmpada da sala
void ativa_alarme() {
    for(int i = 0; i < 3; i++) {

        // liga buzzer e led vermelho
        PORTB |= ALARME;
        PORTD |= LED_VERMELHO;

        _delay_ms(200);

        // desliga buzzer e led vermelho
        PORTB &= ~ALARME;
        PORTD &= ~LED_VERMELHO;

        _delay_ms(200);
    }
}

// ---------------- programa principal ----------------

int main(void) {

    // inicializa recursos básicos do arduino
    // isso ajuda o wire e o lcd i2c a funcionarem corretamente no wokwi
    init();

    // configura d5, d6 e d3 como saídas:
    // d5 = led verde
    // d6 = led vermelho
    // d3 = tranca/led amarelo
    DDRD |= LED_VERDE | LED_VERMELHO | TRANCA;

    // configura d8 e d9 como saídas:
    // d8 = buzzer
    // d9 = luz pwm
    DDRB |= ALARME | (1 << LUZ_PWM);

    // configura d2 e d7 como entradas:
    // d2 = sensor da porta
    // d7 = sensor pir
    DDRD &= ~((1 << PD2) | (1 << PD7));

    // configura as linhas do teclado como saída
    DDRC |= (1 << PC0) | (1 << PC1) | (1 << PC2) | (1 << PC3);

    // inicializa as linhas do teclado em high
    PORTC |= (1 << PC0) | (1 << PC1) | (1 << PC2) | (1 << PC3);

    // configura as colunas do teclado como entrada
    DDRB &= ~((1 << PB2) | (1 << PB3) | (1 << PB4) | (1 << PB5));

    // habilita pull-up interno nas colunas
    PORTB |= (1 << PB2) | (1 << PB3) | (1 << PB4) | (1 << PB5);

    // estado inicial das saídas:
    // leds e tranca desligados
    PORTD &= ~(LED_VERDE | LED_VERMELHO | TRANCA);

    // buzzer desligado
    PORTB &= ~(ALARME);

    // inicializa a uart em 9600 bps
    uart_init(9600);

    // inicializa o lcd
    lcd.init();
    lcd.backlight();
    lcd_mostrar("Sistema", "iniciado");

    // inicializa o timer0 de 1 ms
    timer0_init_1ms();

    // inicializa o pwm da lâmpada no d9
    pwm_luz_init();

    // inicializa a interrupção externa int0 no d2
    interrupcao_porta_init();

    // habilita interrupções globais
    sei();

    // mensagens iniciais no monitor serial e no lcd
    uart_transmitir_string("Sistema iniciado.\n");
    uart_transmitir_string("Digite a senha e pressione A.\n");

    lcd_mostrar("Digite a senha", "e pressione A");

    // vetor para armazenar a senha digitada
    char senha_digitada[MAX_SENHA + 1];

    // í­ndice da próxima posição da senha
    uint8_t indice = 0;

    // usado para evitar leitura repetida da mesma tecla enquanto ela estão pressionada
    char tecla_anterior = 0;

    while(1) {

        // lê o teclado
        char tecla = lerTeclado();

        // se a porta mudou de estado, a interrupção int0 ativou evento_porta
        if(evento_porta == true) {
            evento_porta = false;

            if(PORTA) {
                uart_transmitir_string("INT0: porta fechada.\n");
                lcd_mostrar("Porta", "fechada");
            } else {
                uart_transmitir_string("INT0: porta aberta.\n");
                lcd_mostrar("Porta", "aberta");
            }
        }

        // ---------------- leitura da senha ----------------

        // só processa a tecla se ela for diferente da tecla anterior
        if(tecla && tecla != tecla_anterior) {

            // tecla a confirma a senha
            if(tecla == 'A') {
                senha_digitada[indice] = '\0';

                // verifica se a senha digitada tem 6 caracteres e é igual à senha correta
                if(indice == MAX_SENHA && strcmp(senha_digitada, SENHA_CORRETA) == 0) {

                    // pisca led verde indicando acesso liberado
                    piscar_leds(0);

                    acesso = true;
                    tranca_acionada = false;

                    uart_transmitir_string("ACESSO_LIBERADO\n");
                    lcd_mostrar("ACESSO", "LIBERADO");

                } else {

                    // pisca led vermelho indicando acesso negado
                    piscar_leds(1);

                    acesso = false;
                    tranca_acionada = false;

                    uart_transmitir_string("ACESSO_NEGADO\n");
                    lcd_mostrar("ACESSO", "NEGADO");
                }

                // reinicia a digitação da senha
                indice = 0;
            }

            // tecla * limpa a senha
            else if(tecla == '*') {
                indice = 0;
                acesso = false;
                tranca_acionada = false;

                uart_transmitir_string("Senha apagada.\n");
                lcd_mostrar("Senha", "apagada");
            }

            // demais teclas entram na senha
            else {
                if(indice < MAX_SENHA) {
                    senha_digitada[indice] = tecla;
                    indice++;

                    lcd_mostrar("Digitando senha", "******");

                } else {

                    // se digitar mais que 6 caracteres, nega acesso
                    piscar_leds(1);

                    acesso = false;
                    tranca_acionada = false;
                    indice = 0;

                    uart_transmitir_string("ACESSO_NEGADO\n");
                    lcd_mostrar("ACESSO", "NEGADO");
                }
            }
        }

        // atualiza a tecla anterior
        if(tecla == 0) {
            tecla_anterior = 0;
        } else {
            tecla_anterior = tecla;
        }

        // ---------------- lógica do sistema ----------------

        // caso a pessoa ainda esteja fora da sala
        if(inside == false) {

            // fora da sala, a lâmpada deve ficar apagada
            set_luz_pwm(0);
            luz_acesa = false;

            // caso o acesso tenha sido liberado
            if(acesso == true) {

                // aciona a tranca apenas uma vez
                if(!p_aberta && tranca_acionada == false) {

                    // liga tranca/led amarelo
                    PORTD |= TRANCA;
                    lcd_mostrar("Tranca", "liberada");

                    _delay_ms(1000);

                    // desliga tranca/led amarelo
                    PORTD &= ~TRANCA;

                    // marca que a tranca já foi acionada
                    tranca_acionada = true;

                    lcd_mostrar("Abra a porta", "para entrar");
                }

                // porta abriu corretamente depois do acesso liberado
                if(!PORTA) {
                    p_aberta = true;
                }

                // porta fechou depois de abrir
                // isso significa que a pessoa entrou na sala
                if(PORTA && p_aberta == true) {
                    p_aberta = false;
                    acesso = false;
                    inside = true;
                    tranca_acionada = false;
                    luz_acesa = false;

                    // a luz começa apagada
                    // ela só acende se o pir detectar movimento
                    set_luz_pwm(0);

                    uart_transmitir_string("Porta foi fechada.\n");
                    uart_transmitir_string("Pessoa entrou. Aguardando movimento.\n");

                    lcd_mostrar("Pessoa entrou", "Aguard. movim.");
                }
            }

            // caso não tenha acesso liberado
            else {

                // porta abriu sem acesso
                if(!PORTA) {
                    uart_transmitir_string("ACESSO_NEGADO ");
                    uart_transmitir_string("PORTA FOI ABERTA\n");

                    lcd_mostrar("ALARME!", "Porta aberta");

                    // ativa buzzer e led vermelho
                    ativa_alarme();
                }

                // sensor detectou presença sem acesso
                if(SENSOR) {
                    uart_transmitir_string("ACESSO_NEGADO ");
                    uart_transmitir_string("PRESENCA DETECTADA\n");

                    lcd_mostrar("ALARME!", "Presenca detect.");

                    // ativa buzzer e led vermelho
                    ativa_alarme();
                }
            }
        }

        // caso a pessoa esteja dentro da sala
        else {

            // dentro da sala, a lâmpada só acende se o pir detectar movimento
            if(SENSOR) {

                // liga a lâmpada usando pwm
                set_luz_pwm(DUTY_LUZ_ACESA);

                // envia mensagem apenas quando a luz muda de apagada para acesa
                if(luz_acesa == false) {
                    uart_transmitir_string("Movimento detectado. Luz acesa por PWM.\n");
                    lcd_mostrar("Movimento", "Luz acesa PWM");
                    luz_acesa = true;
                }

            } else {

                // sem movimento, apaga a lâmpada
                set_luz_pwm(0);

                // envia mensagem apenas quando a luz muda de acesa para apagada
                if(luz_acesa == true) {
                    uart_transmitir_string("Sem movimento. Luz apagada.\n");
                    lcd_mostrar("Sem movimento", "Luz apagada");
                    luz_acesa = false;
                }
            }

            // porta abriu para a pessoa sair
            if(!PORTA) {
                p_aberta = true;
            }

            // porta fechou depois de abrir
            // isso significa que a pessoa saiu da sala
            if(PORTA && p_aberta == true) {
                p_aberta = false;
                inside = false;
                luz_acesa = false;

                // apaga a lâmpada
                set_luz_pwm(0);

                uart_transmitir_string("Porta foi fechada.\n");
                uart_transmitir_string("Pessoa saiu. Luz apagada.\n");

                lcd_mostrar("Pessoa saiu", "Luz apagada");
            }
        }

        // pequeno atraso para estabilizar leituras e reduzir repetições
        _delay_ms(25);
    }
}
