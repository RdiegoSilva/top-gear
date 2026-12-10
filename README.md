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
- Pistas: Litoral, Serra (pôr do sol), Cidade (noite) e Cidade Chuva (noite com tempestade, sempre na chuva). Chegando entre os 3 primeiros você avança até a última.
- O box é a faixa amarela e azul no lado esquerdo, um pouco depois da largada. Passe devagar para encher mais.
- Sem combustível, o carro fica lento, mas ainda anda até o box.
- Areia reduz a velocidade. Bater em carros, árvores ou postes empurra o carro.

## Recursos

- Carro 3D: o carro é um modelo low-poly (lataria, cabine com vidros, rodas com aro, retrovisores, aerofólio, faróis e lanternas) que gira de verdade nas curvas e nos rodopios, mostrando a lateral e até a frente, com luz de cima. Carros muito pequenos e distantes usam um desenho simples
- Animação do carro: a carroceria rola nas curvas, afunda ao acelerar e levanta ao frear (suspensão com mola), sacode na zebra, na areia e nos remendos do asfalto, o aerofólio vibra em alta velocidade e o carro gira levemente na curva mostrando a lateral. As rodas giram com a velocidade e viram borrão em alta. Depois de uma batida forte o carro roda
- Direção: a aderência diminui de forma progressiva perto do limite, frear na curva faz o carro entrar mais e deixa a traseira leve, acelerar na curva faz o carro abrir, e o carro patina na largada (mais na chuva)

- Cidade viva: janelas que acendem e apagam, neons pulsando, telão, antenas piscando, holofotes, avião e carros passando na via elevada
- Faróis melhores: dois feixes que seguem a direção do carro, poça de luz no asfalto e brilho no capô; postes com cone de luz

- Pista mais larga e mais longa (cada volta dura bem mais), com carros menores em relação a ela
- Aceleração por marcha: arrancada progressiva, as marchas altas puxam mais devagar, e o motor e o freio têm resposta mais realista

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
