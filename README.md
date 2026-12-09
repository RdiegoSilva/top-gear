# Turbo Estrada (PS2)

Jogo de corrida arcade em pseudo-3D para PlayStation 2, no estilo dos clássicos de 16 bits.

## Controles

| Botão | Função |
|---|---|
| ← → ou analógico esquerdo | Dirigir |
| ↑ ↓ (no menu) | Escolher o item |
| ← → (no menu) | Mudar o valor do item |
| X | Acelerar / começar |
| Quadrado | Frear (virando em alta velocidade: derrapagem) |
| Bolinha | Nitro (3 por corrida) |
| Start | Começar / continuar depois da corrida / pausar durante a corrida |
| Triângulo | Sair da corrida (na pausa) |

## Menus

- Tela de título azul com logo e "APERTE START".
- Tela de opções (moldura azul, itens dourados, item selecionado em destaque): **Pista**, **Nível** (fácil, normal, difícil), **Carro** (equilibrado, veloz, aderente, resistente, com prévia), **Clima** (seco ou chuva) e **Jogar**.

## Como jogar

- 2 voltas contra 11 rivais. Chegando entre os 3 primeiros, você avança de pista.
- Pistas: Litoral, Serra (pôr do sol) e Cidade (noite).
- O box é a faixa amarela e azul no lado esquerdo, um pouco depois da largada. Passe devagar para encher mais.
- Sem combustível, o carro fica lento, mas ainda anda até o box.
- Areia reduz a velocidade. Bater em carros, árvores ou postes empurra o carro.

## Recursos

- Dano e desgaste: batidas tiram potência e fazem o carro puxar para um lado (fumaça e fogo quando está ruim); o pneu gasta mais com derrapagem, freada e escorregão. O box agora também troca pneus e conserta o carro
- Rivais mais espertos: desviam de quem está na frente, ultrapassam pelo lado com espaço, abrem espaço quando você emparelha e pegam a curva por dentro. No nível difícil alguns fecham a porta
- Chuva: menos aderência, poças d'água, pingos, neblina cinza, reflexos no asfalto, respingo atrás dos carros e raios
- 4 carros com características diferentes
- Som sintetizado: motor que muda com a marcha e a rotação, chiado de pneu, areia, batida, nitro, chuva, trovão e bipes da largada

- Física de curva com inércia: acima do limite de aderência o carro escorrega para fora e perde velocidade; frear ou acelerar forte na curva reduz a aderência; areia tem pouca aderência

- Visual mais realista: neblina no horizonte, sombras, luzes de freio, faróis e postes acesos à noite, brilho do sol, vinheta e linhas de velocidade
- Textos em português com acentos

- Mini mapa, velocímetro digital, tempo, combustível, marcha e posição
- Largada com pórtico e semáforo
- Fogo no escapamento na troca de marcha
- Cenários com sol ou lua, nuvens, pássaros, montanhas, mar e prédios

## Compilar

Precisa do PS2SDK e do gsKit. Na pasta com `main.c`, `audsrv_irx.c` e `Makefile` (o módulo de áudio fica embutido no ELF):

    make clean
    make

## Executar

- PCSX2: Sistema > Iniciar arquivo > `turbo.elf`
- PS2: copie o `turbo.elf` para um pendrive e abra pelo uLaunchELF

## Ainda não tem

Música e modo para 2 jogadores.
