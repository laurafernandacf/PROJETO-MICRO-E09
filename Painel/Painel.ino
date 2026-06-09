#include <avr/io.h>
#include <util/delay.h>
#include <string.h>
#include <stdbool.h>

// ------------ CONFIGURAÇÃO DO TECLADO ------------
#define LINHAS 4
#define COLUNAS 4

const char TECLAS_MATRIZ[LINHAS][COLUNAS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};

const uint8_t PINOS_LINHAS[LINHAS] = {PD6, PD7, PB0, PB1};
const uint8_t PORTO_LINHAS[LINHAS] = {0, 0, 1, 1};


const uint8_t PINOS_COLUNAS[COLUNAS] = {PB2, PB3, PB4, PB5};
const uint8_t PORTO_COLUNAS[COLUNAS] = {1, 1, 1, 1};

// ------------ LEDs ------------
// LED verde -> PD5
// LED vermelho -> PD3
#define LED_VERDE_PIN PD5
#define LED_VERM_PIN PD3

#define MAX_SENHA 6
const char SENHA_CORRETA[] = "428877"; 

// ----------------- LEITURA DO TECLADO -----------------
char lerTeclado() {
    for(uint8_t l=0; l<LINHAS; l++){
        if(PORTO_LINHAS[l]==0) PORTD &= ~(1<<PINOS_LINHAS[l]);
        else PORTB &= ~(1<<PINOS_LINHAS[l]);
        _delay_us(5);

        for(uint8_t c=0; c<COLUNAS; c++){
            bool press = false;
            if(PORTO_COLUNAS[c]==0){
                if(!(PIND & (1<<PINOS_COLUNAS[c]))) press=true;
            } else {
                if(!(PINB & (1<<PINOS_COLUNAS[c]))) press=true;
            }
            if(press){
                if(PORTO_LINHAS[l]==0) PORTD |= (1<<PINOS_LINHAS[l]);
                else PORTB |= (1<<PINOS_LINHAS[l]);
                return TECLAS_MATRIZ[l][c];
            }
        }

        if(PORTO_LINHAS[l]==0) PORTD |= (1<<PINOS_LINHAS[l]);
        else PORTB |= (1<<PINOS_LINHAS[l]);
    }
    return 0;
}

// ---------------- LÓGICA DOS LEDs -----------------
void piscar_leds(uint8_t led){ // 0 = verde, 1 = vermelho
    for(int k=0; k<2; k++){
        // Acende
        if(led==0) PORTD |= (1<<LED_VERDE_PIN); 
        else PORTD |= (1<<LED_VERM_PIN);        
        _delay_ms(250);
        
        // Apaga
        if(led==0) PORTD &= ~(1<<LED_VERDE_PIN); 
        else PORTD &= ~(1<<LED_VERM_PIN);        
        _delay_ms(250);
    }
}

int main(void){
    // Configuração dos pinos do Teclado
    DDRD |= (1<<PD6)|(1<<PD7);
    DDRB |= (1<<PB0)|(1<<PB1);
    DDRB &= ~((1<<PB2)|(1<<PB3)|(1<<PB4)|(1<<PB5));
    PORTB |= (1<<PB2)|(1<<PB3)|(1<<PB4)|(1<<PB5);
    PORTD |= (1<<PD6)|(1<<PD7);
    PORTB |= (1<<PB0)|(1<<PB1);

    // Configuração dos pinos dos LEDs como SAÍDA
    DDRD |= (1<<LED_VERDE_PIN) | (1<<LED_VERM_PIN);
    PORTD &= ~((1<<LED_VERDE_PIN) | (1<<LED_VERM_PIN));

    char senha_digitada[MAX_SENHA+1];
    uint8_t indice = 0;
    
    bool acesso = false; 
    char tecla_anterior = 0; 

    while(1){
        char tecla = lerTeclado();
        
        if(tecla && tecla != tecla_anterior){ 
            
            // Tecla ENTER ('A' para confirmar)
            if(tecla == 'A'){
                senha_digitada[indice]='\0';
                
                // Exige que o tamanho esteja exato e a senha correta
                if(indice == MAX_SENHA && strcmp(senha_digitada, SENHA_CORRETA) == 0){
                    piscar_leds(0); // Verde
                    acesso = true;
                } else {
                    piscar_leds(1); // Vermelho
                    acesso = false;
                }
                
                // Reset da tentativa
                indice = 0;
                
            } else {
                // Se ainda não chegou no limite de 6 teclas, armazena
                if(indice < MAX_SENHA){
                    senha_digitada[indice] = tecla;
                    indice++;
                } 
                // Se tentar digitar a 7ª tecla, falha automática
                else {
                    piscar_leds(1); // Vermelho (indica falha de segurança/excesso)
                    acesso = false;
                    indice = 0; // Limpa tudo para forçar o usuário a recomeçar
                }
            }
        }
        
        // Atualiza o estado da tecla (debounce)
        if (tecla == 0) {
            tecla_anterior = 0;
        } else {
            tecla_anterior = tecla;
        }

        _delay_ms(25);
    }
}