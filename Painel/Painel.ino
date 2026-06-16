#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

// ---------------- PINOS ----------------

// Teclado matricial:
// Linhas: PC0, PC1, PC2, PC3  -> A0, A1, A2, A3
// Colunas: PC4, PC5, PB5, PB4 -> A4, A5, D13, D12

#define LED_VERMELHO    (1 << PD6)  // D6 - acesso negado / alarme
#define LED_VERDE       (1 << PD5)  // D5 - acesso liberado

#define PORTA           (PIND & (1 << PD2))   // D2 - HIGH = fechada, LOW = aberta
#define TRANCA          (1 << PD3)             // D3 - tranca / LED amarelo
#define SENSOR          (PIND & (1 << PD7))    // D7 - PIR

#define ALARME          (1 << PB0)             // D8 - buzzer
#define LUZ_PWM         PB1                    // D9 - OC1A - LED branco/lâmpada com PWM

#define MAX_SENHA       6
#define DUTY_LUZ_ACESA  200   // brilho da lâmpada: 0 a 255

// Pinagem do sensor Ultrassonico
#define ECHO PD4    // Verde
#define TRIG PB2    // Azul
#define OUT  PB3    // 

// ---------------- VARIÁVEIS ----------------

bool acesso = false;
bool p_aberta = false;
bool inside = false;
bool tranca_acionada = false;
bool luz_acesa = false;

volatile bool evento_porta = false;
volatile unsigned long timer_ms = 0;

// ------------ CONFIGURAÇÃO DO TECLADO ------------

#define LINHAS          4
#define COLUNAS         4

const char TECLAS_MATRIZ[LINHAS][COLUNAS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};

// Referência de portos:
// 0 = PORTD
// 1 = PORTB
// 2 = PORTC

const uint8_t PINOS_LINHAS[LINHAS] = {PC0, PC1, PC2, PC3};
const uint8_t PORTO_LINHAS[LINHAS] = {2, 2, 2, 2};

const uint8_t PINOS_COLUNAS[COLUNAS] = {PC4, PC5, PB5, PB4};
const uint8_t PORTO_COLUNAS[COLUNAS] = {2, 2, 1, 1};

const char SENHA_CORRETA[] = "428877";

// ----------------- UART -----------------

void uart_init(unsigned long baud) {
    unsigned int ubrr = (F_CPU / 16 / baud) - 1;

    UBRR0H = (unsigned char)(ubrr >> 8);
    UBRR0L = (unsigned char)ubrr;

    // Habilita transmissor e receptor
    UCSR0B = (1 << TXEN0) | (1 << RXEN0);

    // 8 bits, sem paridade, 1 stop bit
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
}

void uart_transmitir_char(char dado) {
    while (!(UCSR0A & (1 << UDRE0)));
    UDR0 = dado;
}

void uart_transmitir_string(const char *texto) {
    while (*texto) {
        uart_transmitir_char(*texto);
        texto++;
    }
}

// ----------------- TIMER0 -----------------
// Timer0 em modo CTC gerando interrupção a cada 1 ms.

void timer0_init_1ms() {
    TCCR0A = (1 << WGM01);              // modo CTC
    TCCR0B = (1 << CS01) | (1 << CS00); // prescaler 64

    OCR0A = 249;                        // 1 ms com 16 MHz e prescaler 64

    TIMSK0 |= (1 << OCIE0A);            // habilita interrupção por comparação A
}

ISR(TIMER0_COMPA_vect) {
    timer_ms++;
}

// ----------------- PWM TIMER1 -----------------
// PWM da lâmpada no pino D9 / PB1 / OC1A.
// A correção está aqui: quando duty = 0, o PWM é desconectado
// e o pino D9 é forçado em LOW para garantir que a luz apague.

void pwm_luz_init() {
    DDRB |= (1 << LUZ_PWM); // D9 como saída

    // Timer1 em Fast PWM de 8 bits.
    // Inicialmente o PWM NÃO é conectado ao pino.
    TCCR1A = (1 << WGM10);
    TCCR1B = (1 << WGM12) | (1 << CS11) | (1 << CS10); // prescaler 64

    OCR1A = 0;

    // Garante D9 em LOW no início
    PORTB &= ~(1 << LUZ_PWM);
}

void set_luz_pwm(uint8_t duty) {
    if(duty == 0) {
        // Desconecta o PWM do pino OC1A
        TCCR1A &= ~(1 << COM1A1);

        OCR1A = 0;

        // Força D9 em LOW
        PORTB &= ~(1 << LUZ_PWM);
    } else {
        // Conecta o PWM ao pino OC1A em modo não inversor
        TCCR1A |= (1 << COM1A1);

        OCR1A = duty;
    }
}

// ----------------- INTERRUPÇÃO EXTERNA -----------------
// INT0 no D2 detecta mudança da porta.

void interrupcao_porta_init() {
    DDRD &= ~(1 << PD2); // D2 como entrada

    // Interrupção INT0 em qualquer mudança lógica
    EICRA |= (1 << ISC00);
    EICRA &= ~(1 << ISC01);

    EIMSK |= (1 << INT0); // habilita INT0
}

ISR(INT0_vect) {
    evento_porta = true;
}

// ----------------- LEITURA DO TECLADO -----------------

char lerTeclado() {
    for(uint8_t l = 0; l < LINHAS; l++) {

        // Coloca a linha atual em LOW
        if(PORTO_LINHAS[l] == 0) {
            PORTD &= ~(1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 1) {
            PORTB &= ~(1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 2) {
            PORTC &= ~(1 << PINOS_LINHAS[l]);
        }

        _delay_us(5);

        for(uint8_t c = 0; c < COLUNAS; c++) {
            bool press = false;

            if(PORTO_COLUNAS[c] == 0) {
                if(!(PIND & (1 << PINOS_COLUNAS[c]))) press = true;
            } else if(PORTO_COLUNAS[c] == 1) {
                if(!(PINB & (1 << PINOS_COLUNAS[c]))) press = true;
            } else if(PORTO_COLUNAS[c] == 2) {
                if(!(PINC & (1 << PINOS_COLUNAS[c]))) press = true;
            }

            if(press) {
                // Devolve a linha para HIGH antes de encerrar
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

        // Devolve a linha para HIGH
        if(PORTO_LINHAS[l] == 0) {
            PORTD |= (1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 1) {
            PORTB |= (1 << PINOS_LINHAS[l]);
        } else if(PORTO_LINHAS[l] == 2) {
            PORTC |= (1 << PINOS_LINHAS[l]);
        }
    }

    return 0;
}

// ---------------- LÓGICA DOS LEDs -----------------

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

// ---------------- FUNÇÃO DE ALARME ----------------
// Alarme somente em situação indevida.
// Pisca LED vermelho e toca buzzer.
// LED branco é usado apenas como lâmpada da sala.

void ativa_alarme() {
    for(int i = 0; i < 3; i++) {
        PORTB |= ALARME;
        PORTD |= LED_VERMELHO;

        _delay_ms(200);

        PORTB &= ~ALARME;
        PORTD &= ~LED_VERMELHO;

        _delay_ms(200);
    }
}

// Mede a largura do pulso ECHO em microssegundos
uint32_t ultrasonic_read_us(void){
  uint32_t count = 0;
  _delay_ms(100);

  PORTB &= ~(1 << TRIG);
  _delay_us(2);

  PORTB |= (1 << TRIG);
  _delay_us(10);
  PORTB &= ~(1 << TRIG);

  while (!(PIND & (1 << ECHO)));

  while (PIND & (1 << ECHO)){
    _delay_us(1);
    count++;

    if (count > 30000){
      return 0;
    }
  }

  return count;
}

uint16_t ultrasonic_read_cm(void){
  uint32_t time_us = ultrasonic_read_us();

  if (time_us == 0){
    return 999;
  }

  return (uint16_t)(time_us / 58);
}

// ---------------- PROGRAMA PRINCIPAL ----------------

int main(void) {

    // Saídas no PORTD: LED verde, LED vermelho e tranca
    DDRD |= LED_VERDE | LED_VERMELHO | TRANCA;

    // Saídas no PORTB: buzzer e luz PWM
    DDRB |= ALARME | (1 << LUZ_PWM) | (1 << TRIG) | (1 << OUT);

    DDRD &= ~(1 << ECHO);
    PORTB &= ~(1 << OUT);

    // Entradas: porta em D2 e PIR em D7
    DDRD &= ~((1 << PD2) | (1 << PD7));

    // Linhas do teclado como saída
    DDRC |= (1 << PC0) | (1 << PC1) | (1 << PC2) | (1 << PC3);

    // Inicializa linhas em HIGH
    PORTC |= (1 << PC0) | (1 << PC1) | (1 << PC2) | (1 << PC3);

    // Colunas como entrada
    DDRC &= ~((1 << PC4) | (1 << PC5));
    DDRB &= ~((1 << PB4) | (1 << PB5));

    // Pull-up nas colunas
    PORTC |= (1 << PC4) | (1 << PC5);
    PORTB |= (1 << PB4) | (1 << PB5);

    // Estado inicial das saídas
    PORTD &= ~(LED_VERDE | LED_VERMELHO | TRANCA);
    PORTB &= ~(ALARME);

    uart_init(9600);
    timer0_init_1ms();
    pwm_luz_init();
    interrupcao_porta_init();

    sei();

    uart_transmitir_string("Sistema iniciado.\n");
    uart_transmitir_string("Digite a senha e pressione A.\n");

    char senha_digitada[MAX_SENHA + 1];
    uint8_t indice = 0;
    char tecla_anterior = 0;

    while(1) {
        uint16_t distancia = ultrasonic_read_cm();

        if (distancia >= 5 && distancia <= 30){ PORTB |= (1 << OUT);}
        else{PORTB &= ~(1 << OUT);}

        char tecla = lerTeclado();

        // Registra evento da interrupção externa da porta
        if(evento_porta == true) {
            evento_porta = false;

            if(PORTA) {
                uart_transmitir_string("INT0: porta fechada.\n");
            } else {
                uart_transmitir_string("INT0: porta aberta.\n");
            }
        }

        // ---------------- LEITURA DA SENHA ----------------

        if(tecla && tecla != tecla_anterior) {

            // Tecla A confirma a senha
            if(tecla == 'A') {
                senha_digitada[indice] = '\0';

                if(indice == MAX_SENHA && strcmp(senha_digitada, SENHA_CORRETA) == 0) {
                    piscar_leds(0);

                    acesso = true;
                    tranca_acionada = false;

                    uart_transmitir_string("ACESSO_LIBERADO\n");
                } else {
                    piscar_leds(1);

                    acesso = false;
                    tranca_acionada = false;

                    uart_transmitir_string("ACESSO_NEGADO\n");
                }

                indice = 0;
            }

            // Tecla * limpa a senha
            else if(tecla == '*') {
                indice = 0;
                acesso = false;
                tranca_acionada = false;

                uart_transmitir_string("Senha apagada.\n");
            }

            // Demais teclas entram na senha
            else {
                if(indice < MAX_SENHA) {
                    senha_digitada[indice] = tecla;
                    indice++;
                } else {
                    piscar_leds(1);

                    acesso = false;
                    tranca_acionada = false;
                    indice = 0;

                    uart_transmitir_string("ACESSO_NEGADO\n");
                }
            }
        }

        if(tecla == 0) {
            tecla_anterior = 0;
        } else {
            tecla_anterior = tecla;
        }

        // ---------------- LÓGICA DO SISTEMA ----------------

        // Pessoa ainda está fora da sala
        if(inside == false) {

            // Fora da sala, a lâmpada deve ficar sempre apagada
            set_luz_pwm(0);
            luz_acesa = false;

            // Caso tenha acesso liberado
            if(acesso == true) {

                // Aciona a tranca apenas uma vez
                if(!p_aberta && tranca_acionada == false) {
                    PORTD |= TRANCA;
                    _delay_ms(1000);
                    PORTD &= ~TRANCA;

                    tranca_acionada = true;
                }

                // Porta abriu corretamente depois do acesso liberado
                if(!PORTA) {
                    p_aberta = true;
                }

                // Porta fechou depois de abrir: pessoa entrou
                if(PORTA && p_aberta == true) {
                    p_aberta = false;
                    acesso = false;
                    inside = true;
                    tranca_acionada = false;
                    luz_acesa = false;

                    // Luz começa apagada e só acende com movimento
                    set_luz_pwm(0);

                    uart_transmitir_string("Porta foi fechada.\n");
                    uart_transmitir_string("Pessoa entrou. Aguardando movimento.\n");
                }
            }

            // Caso não tenha acesso liberado
            else {

                // Porta abriu sem acesso
                if(!PORTA) {
                    uart_transmitir_string("ACESSO_NEGADO ");
                    uart_transmitir_string("PORTA FOI ABERTA\n");

                    ativa_alarme();
                }

                // Sensor detectou presença sem acesso
                if(SENSOR) {
                    uart_transmitir_string("ACESSO_NEGADO ");
                    uart_transmitir_string("PRESENCA DETECTADA\n");

                    ativa_alarme();
                }
            }
        }

        // Pessoa está dentro da sala
        else {

            // Dentro da sala, a lâmpada só acende se o PIR detectar movimento
            if(SENSOR) {
                set_luz_pwm(DUTY_LUZ_ACESA);

                if(luz_acesa == false) {
                    uart_transmitir_string("Movimento detectado. Luz acesa por PWM.\n");
                    luz_acesa = true;
                }
            } else {
                set_luz_pwm(0);

                if(luz_acesa == true) {
                    uart_transmitir_string("Sem movimento. Luz apagada.\n");
                    luz_acesa = false;
                }
            }

            // Porta abriu para a pessoa sair
            if(!PORTA) {
                p_aberta = true;
            }

            // Porta fechou depois de abrir: pessoa saiu
            if(PORTA && p_aberta == true) {
                p_aberta = false;
                inside = false;
                luz_acesa = false;

                set_luz_pwm(0);

                uart_transmitir_string("Porta foi fechada.\n");
                uart_transmitir_string("Pessoa saiu. Luz apagada.\n");
            }
        }

        _delay_ms(25);
    }
}