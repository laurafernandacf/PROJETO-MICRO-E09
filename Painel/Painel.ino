#include <avr/io.h>
#include <util/delay.h>
#include <string.h>
#include <stdbool.h>

#define LED_VERMELHO    (1 << PD6)                  // Pino do Led Vermelho
#define LED_VERDE       (1 << PD5)                  // Pino do Led Verde
#define TRANCA          (1 << PD4)                  // Pino da Tranca
#define MAGNETICO       ((PIND & (1 << PD2)) != 0)  // Leitura do Sensor Magnético (Fechado = True, Aberto = False)
#define MAX_SENHA       6                           // Auxiliar na verificação de teclas pressionadas

volatile bool acesso = false;

// ------------ CONFIGURAÇÃO DO TECLADO ------------
#define LINHAS          4                           // Definição de Linhas para o Teclado Matricial
#define COLUNAS         4                           // Definição de Colunas para o Teclado Matricial

const char TECLAS_MATRIZ[LINHAS][COLUNAS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};

// Referência de Portos: 0 = PORTD, 1 = PORTB, 2 = PORTC
const uint8_t PINOS_LINHAS[LINHAS] = {PC0, PC1, PC2, PC3};
const uint8_t PORTO_LINHAS[LINHAS] = {2, 2, 2, 2}; // Todos no PORTC

const uint8_t PINOS_COLUNAS[COLUNAS] = {PC4, PC5, PB5, PB4};
const uint8_t PORTO_COLUNAS[COLUNAS] = {2, 2, 1, 1}; // PC4 e PC5 no PORTC, PB5 e PB4 no PORTB

const char SENHA_CORRETA[] = "428877"; 

// ----------------- LEITURA DO TECLADO -----------------
char lerTeclado() {
    for(uint8_t l=0; l<LINHAS; l++){
        
        // 1. Coloca a linha atual em LOW
        if(PORTO_LINHAS[l]==0) PORTD &= ~(1<<PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l]==1) PORTB &= ~(1<<PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l]==2) PORTC &= ~(1<<PINOS_LINHAS[l]);
        
        _delay_us(5); // Tempo para estabilização elétrica

        for(uint8_t c=0; c<COLUNAS; c++){
            bool press = false;
            
            // 2. Lê se alguma coluna foi puxada para LOW (botão pressionado)
            if(PORTO_COLUNAS[c]==0){
                if(!(PIND & (1<<PINOS_COLUNAS[c]))) press=true;
            } else if(PORTO_COLUNAS[c]==1) {
                if(!(PINB & (1<<PINOS_COLUNAS[c]))) press=true;
            } else if(PORTO_COLUNAS[c]==2) {
                if(!(PINC & (1<<PINOS_COLUNAS[c]))) press=true;
            }
            
            if(press){
                // 3. Devolve a linha para HIGH antes de encerrar
                if(PORTO_LINHAS[l]==0) PORTD |= (1<<PINOS_LINHAS[l]);
                else if(PORTO_LINHAS[l]==1) PORTB |= (1<<PINOS_LINHAS[l]);
                else if(PORTO_LINHAS[l]==2) PORTC |= (1<<PINOS_LINHAS[l]);
                
                return TECLAS_MATRIZ[l][c];
            }
        }

        // 4. Devolve a linha para HIGH e testa a próxima
        if(PORTO_LINHAS[l]==0) PORTD |= (1<<PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l]==1) PORTB |= (1<<PINOS_LINHAS[l]);
        else if(PORTO_LINHAS[l]==2) PORTC |= (1<<PINOS_LINHAS[l]);
    }
    return 0;
}

// ---------------- LÓGICA DOS LEDs -----------------
void piscar_leds(uint8_t led){ // 0 = verde, 1 = vermelho
    for(int k=0; k<2; k++){
        // Acende
        if(led==0) PORTD |= LED_VERDE; 
        else PORTD |= LED_VERMELHO;        
        _delay_ms(250);
        
        // Apaga
        if(led==0) PORTD &= ~LED_VERDE; 
        else PORTD &= ~LED_VERMELHO;        
        _delay_ms(250);
    }
}

int main(void){
    
    // ============ CONFIGURAÇÃO DOS PINOS DO TECLADO ============
    
    PORTD &= ~TRANCA; // Garante que o pino inicie desligado

    // Configuração dos pinos de saida
    DDRD |= LED_VERDE | LED_VERMELHO | TRANCA;
    // Linhas configuradas como SAÍDA (PC0 a PC3)
    DDRC |= (1<<PC0) | (1<<PC1) | (1<<PC2) | (1<<PC3);
    // Inicializa todas as linhas em estado HIGH
    PORTC |= (1<<PC0) | (1<<PC1) | (1<<PC2) | (1<<PC3);

    // Colunas configuradas como ENTRADA (PC4, PC5, PB5, PB4)
    DDRC &= ~((1<<PC4) | (1<<PC5));
    DDRB &= ~((1<<PB4) | (1<<PB5));
    // Ativação dos resistores de PULL-UP nas colunas
    PORTC |= (1<<PC4) | (1<<PC5); 
    PORTB |= (1<<PB4) | (1<<PB5); 

    // ==========================================================

    // Inicia os LEDs apagados
    PORTD &= ~(LED_VERDE | LED_VERMELHO);

    char senha_digitada[MAX_SENHA+1];
    uint8_t indice = 0;
     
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

        if(acesso == true){
            PORTD |= TRANCA;
        }
    }
}