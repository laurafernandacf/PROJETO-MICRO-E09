#include <avr/io.h>
#include <util/delay.h>
#include <string.h>
#include <stdbool.h>

#define F_CPU 16000000UL

// Pinos Reservados para o Teclado Matricial PC0 a PC5, PB5 e PB4
#define LED_VERMELHO    (1 << PD6)
#define LED_VERDE       (1 << PD5)

#define PORTA           (PIND & (1 << PD2))   // HIGH = fechada, LOW = aberta
#define TRANCA          (1 << PD3) // Tranca elétrica
#define LUZ             (1 << PD4) // Lâmpada
#define SENSOR          (PIND & (1 << PD7))   // Sensor PIR
#define MAX_SENHA       6
#define ALARME          (1 << PB0) // Buzzer

bool acesso = false;
bool p_aberta = false;
short int p_count = 0;
bool inside = false;

// ------------ CONFIGURAÇÃO DO TECLADO ------------
#define LINHAS          4
#define COLUNAS         4

const char TECLAS_MATRIZ[LINHAS][COLUNAS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};

// Referência de Portos: 0 = PORTD, 1 = PORTB, 2 = PORTC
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

// ----------------- LEITURA DO TECLADO -----------------
char lerTeclado() {
    for(uint8_t l = 0; l < LINHAS; l++) {

        // Coloca a linha atual em LOW
        if(PORTO_LINHAS[l] == 0) PORTD &= ~(1 << PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l] == 1) PORTB &= ~(1 << PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l] == 2) PORTC &= ~(1 << PINOS_LINHAS[l]);

        _delay_us(5);

        for(uint8_t c = 0; c < COLUNAS; c++) {
            bool press = false;

            // Lê se alguma coluna foi puxada para LOW
            if(PORTO_COLUNAS[c] == 0) {
                if(!(PIND & (1 << PINOS_COLUNAS[c]))) press = true;
            } else if(PORTO_COLUNAS[c] == 1) {
                if(!(PINB & (1 << PINOS_COLUNAS[c]))) press = true;
            } else if(PORTO_COLUNAS[c] == 2) {
                if(!(PINC & (1 << PINOS_COLUNAS[c]))) press = true;
            }

            if(press) {
                // Devolve a linha para HIGH antes de encerrar
                if(PORTO_LINHAS[l] == 0) PORTD |= (1 << PINOS_LINHAS[l]);
                else if(PORTO_LINHAS[l] == 1) PORTB |= (1 << PINOS_LINHAS[l]);
                else if(PORTO_LINHAS[l] == 2) PORTC |= (1 << PINOS_LINHAS[l]);

                return TECLAS_MATRIZ[l][c];
            }
        }

        // Devolve a linha para HIGH
        if(PORTO_LINHAS[l] == 0) PORTD |= (1 << PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l] == 1) PORTB |= (1 << PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l] == 2) PORTC |= (1 << PINOS_LINHAS[l]);
    }

    return 0;
}

// ---------------- LÓGICA DOS LEDs -----------------
void piscar_leds(uint8_t led) {
    for(int k = 0; k < 2; k++) {
        if(led == 0) PORTD |= LED_VERDE;
        else PORTD |= LED_VERMELHO;

        _delay_ms(250);

        if(led == 0) PORTD &= ~LED_VERDE;
        else PORTD &= ~LED_VERMELHO;

        _delay_ms(250);
    }
}

// Função Alarme

void ativa_alarme() {
    for(int i=0; i < 3; i++){
        PORTB |= ALARME;
        PORTD |= LUZ;
        _delay_ms(200);
        PORTB &= ~ALARME;
        PORTD &= ~LUZ;
        _delay_ms(200);
    }
}

void ativa_aviso() {
    for(int i=0; i < 4; i++){
        PORTB |= ALARME;
        _delay_ms(500);
        PORTB &= ~ALARME;
        _delay_ms(250);
    }
}

int main(void) {

    DDRD |= LED_VERDE | LED_VERMELHO | TRANCA | LUZ;
    DDRB |= ALARME;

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

    // LEDs apagados
    PORTD &= ~(LED_VERDE | LED_VERMELHO | LUZ);
    PORTB &= ~(ALARME);

    // Inicializa UART em 9600 bps
    uart_init(9600);

    char senha_digitada[MAX_SENHA + 1];
    uint8_t indice = 0;
    char tecla_anterior = 0;

    while(1) {
        char tecla = lerTeclado();

        if(tecla && tecla != tecla_anterior) {

            // Tecla A confirma a senha
            if(tecla == 'A') {
                senha_digitada[indice] = '\0';

                if(indice == MAX_SENHA && strcmp(senha_digitada, SENHA_CORRETA) == 0) {
                    piscar_leds(0);
                    acesso = true;

                    // Envia para a central
                    uart_transmitir_string("ACESSO_OK\n");
                } else {
                    piscar_leds(1);
                    acesso = false;

                    // Envia para a central
                    uart_transmitir_string("ACESSO_NEGADO\n");
                }

                indice = 0;
            }

            // Tecla * limpa a senha
            else if(tecla == '*') {
                indice = 0;
                acesso = false;
            }

            // Demais teclas entram na senha
            else {
                if(indice < MAX_SENHA) {
                    senha_digitada[indice] = tecla;
                    indice++;
                } else {
                    piscar_leds(1);
                    acesso = false;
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

        // Resposta para dentro de casa

        if(inside == false){
            if(acesso == true){
                if(acesso == true && !p_aberta){
                    PORTD |= TRANCA;
                    _delay_ms(1000);
                    PORTD &= ~TRANCA;
                }

                if(!PORTA){
                    p_aberta = true;
                    p_count++;
                }
                if(!PORTA && (p_count >= 5)){
                    ativa_aviso();
                    uart_transmitir_string("Porta está aberta\n");
                    p_count = 0;
                }
                // Porta que estáva aberta foi fechada
                if(PORTA && (p_aberta == true)){
                    p_aberta = false;
                    p_count = 0;
                    acesso = false;
                    inside = true;
                    uart_transmitir_string("Porta foi Fechada\n");
                }
            }else {
                // Sem Acesso e Porta abriu
                if(!PORTA){
                    uart_transmitir_string("ACESSO_NEGADO ");
                    uart_transmitir_string("PORTA FOI ABERTA\n");
                    ativa_alarme();
                }
                // Sem Acesso Sensor dectou
                if(SENSOR){
                    uart_transmitir_string("ACESSO_NEGADO ");
                    uart_transmitir_string("PRESENÇA DETECTADA\n");
                    ativa_alarme();
                }
            }
        } else {
            PORTD |= LUZ;

            if(!PORTA){
                p_aberta = true;
                p_count++;
            }
            if(!PORTA && (p_count >= 5)){
                ativa_aviso();
                uart_transmitir_string("Porta está aberta\n");
                p_count = 0;
            }
            // Porta que estáva aberta foi fechada
            if(PORTA && (p_aberta == true)){
                p_aberta = false;
                p_count = 0;
                inside = false;
                PORTD &= ~LUZ;
                uart_transmitir_string("Porta foi Fechada\n");
            }

        }

        _delay_ms(25);
    }
}