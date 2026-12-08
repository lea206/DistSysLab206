
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define PORT 5000
#define MAX_MACHINE 10
#define TAILLE_BUFFER 1024

int NOMBRE_MACHINE;
int clients[MAX_MACHINE];
int error = 0;
int ack = 0;

int VALEUR_BCAST;
int DESTINATAIRES;

/* Lecture du nombre de processus et de BCAST */
void nombre_machine(char *chemin)
{
    FILE *fichier = fopen(chemin, "r");

    if (fichier == NULL)
    {
        perror("Erreur lors de l'ouverture du fichier");
        return;
    }

    if (fscanf(fichier, "%d", &NOMBRE_MACHINE) != 1)
    {
        fprintf(stderr, "Impossible de lire le nombre de processus\n");
        fclose(fichier);
        return;
    }

    char instruction[32];

    if (fscanf(fichier, "%31s %d %d",
               instruction, &VALEUR_BCAST, &DESTINATAIRES) != 3 ||
        strcmp(instruction, "BCAST") != 0)
    {
        fprintf(stderr, "Instruction BCAST invalide\n");
        NOMBRE_MACHINE = 0;
        fclose(fichier);
        return;
    }

    fclose(fichier);
}

/* Envoi d'un message */
int envoyer_message(int socket_fd, const char *message)
{
    if (send(socket_fd, message, strlen(message), 0) < 0)
    {
        perror("Erreur lors de l'envoi");
        error++;

        if (error > (NOMBRE_MACHINE - 1) / 2)
        {
            fprintf(stderr, "Nombre de pannes trop élevé\n");
            return 1;
        }
    }

    return 0;
}

/* Reception d'un message */
int recevoir_message(int socket_fd, char *buffer, int taille)
{
    int octets = recv(socket_fd, buffer, taille - 1, 0);

    if (octets < 0)
    {
        perror("Erreur lors de la réception");
        return -1;
    }

    if (octets == 0)
    {
        printf("Connexion fermée\n");
        return 0;
    }

    buffer[octets] = '\0';

    return octets;
}

/* Serveur : processus 0 */
void run_server()
{
    int server_fd;
    struct sockaddr_in adresse;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1)
    {
        perror("Erreur socket");
        return;
    }

    int option = 1;

    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &option, sizeof(option));

    memset(&adresse, 0, sizeof(adresse));

    adresse.sin_family = AF_INET;
    adresse.sin_addr.s_addr = INADDR_ANY;
    adresse.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&adresse,
             sizeof(adresse)) < 0)
    {
        perror("Erreur bind");
        close(server_fd);
        return;
    }

    if (listen(server_fd, NOMBRE_MACHINE - 1) < 0)
    {
        perror("Erreur listen");
        close(server_fd);
        return;
    }

    printf("[Serveur] En attente de connexions...\n");

    /* Acceptation des connexions */
    for (int i = 0; i < NOMBRE_MACHINE - 1; i++)
    {
        int client_fd = accept(server_fd, NULL, NULL);

        if (client_fd < 0)
        {
            perror("Erreur accept");
            continue;
        }

        clients[i] = client_fd;

        printf("[Serveur] Client %d connecté\n", i + 1);
    }

    /* Envoi de PROPOSE à tous les clients */
    char message[TAILLE_BUFFER];

    snprintf(message, sizeof(message),
             "[Propose, %d]", VALEUR_BCAST);

    for (int i = 0; i < NOMBRE_MACHINE - 1; i++)
    {
        envoyer_message(clients[i], message);
    }

    /* Réception des ACK */
    for (int i = 0; i < NOMBRE_MACHINE - 1; i++)
    {
        char reponse[TAILLE_BUFFER];

        int resultat = recevoir_message(
            clients[i], reponse, sizeof(reponse)
        );

        if (resultat > 0 && strcmp(reponse, "ACK") == 0)
        {
            printf("[Serveur] ACK reçu du client %d\n", i + 1);
            ack++;
        }
    }

    /* Vérification de la majorité */
    if (ack + 1 >= (NOMBRE_MACHINE / 2) + 1)
    {
        printf("[Serveur] COMMIT : %d\n", VALEUR_BCAST);

        snprintf(message, sizeof(message),
                 "[Commit, %d]", VALEUR_BCAST);

        /* Envoi de COMMIT à tous les clients */
        for (int i = 0; i < NOMBRE_MACHINE - 1; i++)
        {
            envoyer_message(clients[i], message);
        }

        printf("[Process 0] DELIVERED %d\n", VALEUR_BCAST);
    }
    else
    {
        printf("[Serveur] Majorité non atteinte\n");
    }

    /* Fermeture des connexions */
    for (int i = 0; i < NOMBRE_MACHINE - 1; i++)
    {
        if (clients[i] >= 0)
            close(clients[i]);
    }

    close(server_fd);
}

/* Client : processus follower */
void run_client(int id)
{
    int sock;
    struct sockaddr_in adresse;
    char message[TAILLE_BUFFER];

    sock = socket(AF_INET, SOCK_STREAM, 0);

    if (sock < 0)
    {
        perror("Erreur socket client");
        return;
    }

    memset(&adresse, 0, sizeof(adresse));

    adresse.sin_family = AF_INET;
    adresse.sin_port = htons(PORT);

    inet_pton(AF_INET, "127.0.0.1", &adresse.sin_addr);

    if (connect(sock, (struct sockaddr *)&adresse, sizeof(adresse)) < 0)
    {
        perror("Erreur connect");
        close(sock);
        return;
    }

    printf("[Client] Connecté au serveur\n");

    /* Attente de PROPOSE */
    int resultat = recevoir_message(sock, message, sizeof(message));

    if (resultat <= 0)
    {
        close(sock);
        return;
    }

    printf("[Client] Message reçu : %s\n", message);

    int valeur;

    if (sscanf(message, "[Propose, %d]", &valeur) != 1)
    {
        fprintf(stderr, "[Process %d] PROPOSE invalide\n", id);
        close(sock);
        return;
    }

    /* Réponse ACK */
    if (envoyer_message(sock, "ACK") == 1)
    {
        close(sock);
        return;
    }

    /* Attente de COMMIT */
    resultat = recevoir_message(sock, message, sizeof(message));

    if (resultat > 0 &&
        sscanf(message, "[Commit, %d]", &valeur) == 1)
    {
        printf("[Process %d] DELIVERED %d\n", id, valeur);
    }

    close(sock);
}

/* Programme principal */
int main(int argc, char **argv)
{
    if (argc != 3)
    {
        fprintf(stderr, "Usage : %s <id> <fichier>\n", argv[0]);
        return 1;
    }

    const char *protocol = getenv("PROTOCOL");

    if (protocol == NULL)
    {
        fprintf(stderr, "PROTOCOL is not set\n");
        return 1;
    }

    if (strcmp(protocol, "RAFT") == 0)
    {
        int id = atoi(argv[1]);

        if (id == 0)
        {
            nombre_machine(argv[2]);

            if (NOMBRE_MACHINE < 1 ||
                NOMBRE_MACHINE > MAX_MACHINE ||
                DESTINATAIRES < 1 ||
                DESTINATAIRES > NOMBRE_MACHINE)
            {
                fprintf(stderr, "Paramètres du test invalides\n");
                return 1;
            }

            run_server();
        }
        else
        {
            sleep(2);
            run_client(id);
        }
    }
    else
    {
        fprintf(stderr, "Protocole non pris en charge : %s\n", protocol);
        return 1;
    }

    return 0;
}
