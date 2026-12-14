#pragma once

#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include <iostream>
#include <cstdlib>
#include <cstring>
#include <thread>

using namespace std;

//perror stampa l'errore, runtime error si comporta come una exit
//ricorda che dato che viene sostituito dal preprocessore devi per forza wrapparlo
//con le graffe se no il throw avverrà fuori da un'ipotetica if causando errori strani
#define errr(str) perror(str); throw runtime_error(str)

struct sockaddr_in address_of(const char* ip, ushort port) {
    struct sockaddr_in result = {0};

    result.sin_family = AF_INET;

    if(ip != NULL) {
        result.sin_addr.s_addr = inet_addr(ip);
    } else {
        result.sin_addr.s_addr = INADDR_ANY;
    }

    result.sin_port = htons(port);

    return result;
}


/*
nota importante, dato che possiamo dentro le classi riscrivere send e recv come metodi, consiglio di specificare il namespace,
specificando "::socket" diciamo "socket è definito nel namespace globale" (quello default di C, in quanto non ha il concetto di namespace)
altrimenti ad esempio nella classe Tcp si potrebbe confondere ( intendi il send globale o il send della classe? possibile errore )
*/
class SocketHolder {
    public:
        struct sockaddr_in sa;
        int sockfd;

        SocketHolder(const char* ip, ushort port, int type) {
            sa = address_of(ip, port);
            sockfd = ::socket(AF_INET, type, 0);
            if (sockfd < 0)
            {
                errr("socket fail");
            }

            // se usiamo 0.0.0.0 allora vogliamo hostare un server, fai il bind direttamente
            if(sa.sin_addr.s_addr == INADDR_ANY) {
                if (::bind(sockfd, (struct sockaddr*) &sa, sizeof(sa)) < 0)
                {
                    close(sockfd);
                    errr("bind failed");
                }
                
            }
            
        }

        ~SocketHolder() {
            if (sockfd >= 0)
            {
                ::close(sockfd);
            }            
        }
};

/*
Note: I metodi send e recv definiti sono pensati come invio di un singola struct, non array o altra roba strana,
se devi inviare più strutture (improbabile), o crei una seconda struct di dimensione fissa o invii un int che ne specifica
la dimensione e poi continui in quel modo a fare le read da parte receiver e le send da parte sender 
*/

class UdpTunnel : public SocketHolder {
    public:
        UdpTunnel(const char* ip, ushort port) : SocketHolder(ip, port, SOCK_DGRAM) {
            
        }

        template<typename T>
        void send(T* data, sockaddr_in* to) {
            int err = ::sendto(sockfd, data, sizeof(T), 0, (struct sockaddr*) to, sizeof(*to));
            if (err == -1)
            {
                errr("send");
            }
            
        }

        template<typename T>
        T recv(sockaddr_in* from) {
            T data = {0};
            socklen_t dump = sizeof(*from);
            
            int err = ::recvfrom(sockfd, &data, sizeof(data), 0, (struct sockaddr*) from, &dump);
            if (err == -1)
            {
                errr("receive");
            }

            return data;
        }
};

class TcpClient : public SocketHolder {
    public:
        TcpClient(const char* ip, ushort port) : SocketHolder(ip, port, SOCK_STREAM) {
            int err = ::connect(sockfd, (struct sockaddr*) &sa, sizeof(sa));
            if (err < 0)
            {
                errr("client connect");
            }
            
        }

        template<typename T>
        void send(T data) {

            int err = ::send(sockfd, &data, sizeof(data), 0);
            if (err == -1)
            {
                errr("client send");
            }
            
        }

        template<typename T>
        T recv() {
            T data = {0};
            
            int err = ::recv(sockfd, &data, sizeof(data), 0);
            if (err == -1)
            {
                errr("client receive");
            }

            return data;
        }
};

//questa è una classe astratta base per fare il server tcp in quanto ha un metodo non implementato
class TcpServer : public SocketHolder {
    public:
        thread accepting_thread;

        TcpServer(ushort port, int max_clients) : SocketHolder(NULL, port, SOCK_STREAM) {
            if(::listen(sockfd, max_clients) < 0 )
            {
                errr("listen clients");
            }

            accepting_thread = thread(&TcpServer::accept, this);
        }

        void accept() {
            struct sockaddr_in client_addr;

            socklen_t lll = sizeof(info.sa);
            int client_sock = ::accept(sockfd, &client_addr, &lll);

            if (info.sockfd < 0)
            {
                errr("accept");
            }
            
            //auto in c++ e in c sono diversi, in c++ ti permette di usare tipo implicito
            auto thread = thread(&TcpServer::handle_client, this, client_sock, client_addr);
            thread.detach();
            
        }

        //metodo da implementare, quando estendi la classe se devi tenere traccia di roba puoi
        //anche aggiungere attributi quali mutex, mappe etc...
        virtual void handle_client(int client_sock, struct sockaddr_in client_addr) = 0;

        template<typename T>
        void send(T data, int sock_client) {
            int err = ::send(sock_client, &data, sizeof(data), 0);
            if (err == -1)
            {
                errr("server send");
            }
            
        }

        template<typename T>
        T recv(int sock_client) {
            T data = {0};
            
            int err = ::recv(sock_client, &data, sizeof(data), 0);
            if (err == -1)
            {
                errr("server receive");
            }

            //pericolo, in caso di Ctrl+C err == 0, qui non viene gestito, 
            //per questo può essere necessario definire un altrà funzione ad hoc
            //per questo ho creato safe_recv durante uno dei compiti

            return data;
        }


        //err intesa come parametro di output, passa un puntatore per salvare l'output dell'errore, se
        //ritorna falso, gestisci la chiusura della connessione come ti pare piu comodo
        template<typename T>
        T safe_recv(int sock_client, bool* err) {
            bool error = false;
            T data = {0};
            
            int err = ::recv(sock_client, &data, sizeof(data), 0);
            if (err <= 0)
            {
                error = true;
            }

            *err = error;
            return data;
        }
};

/*
Altra roba utile per reti e per c++ in generale, userete in qualche modo queste librerie 
(se vi piace risparmiare tempo imparate anche solo le basi e 2-3 metodi, in caso l'intellisense & stackoverflow vi aiuta)



#include <thread>

pthread è buona per c, ma con thread devi fare molto meno traffico, alcuni esempi di come viene gestito sono nel server, esempi importanti

thread(nome_funzione, argomento1, argomento2, ...)  // funziona come la printf
thread(&Classe::metodo, instanza_classe, argomento1, argomento2, ...) // in caso volete usare un metodo della classe su un thread, usato in accept e handle client
thread.detach() //equivalente di pthread detach, fregatene della gestione della chiusura del thread



#include <mutex>

usuale ai pthread mutex, solo che meno casini da gestire, non dovete fare l'init, ne destroy, ne altre cianfrusaglie, 
basta dichiaralo, il costruttore di base se la vedrà lui.

mutex mux;

mux.lock();
// sezione critica
mux.unlock();

c è anche mutex::try_lock, ritorna true se riesce a ottenere il lock se no ritorna false, mai avuto necessità di usarlo



#include <map>

associazione chiave valore, una chiave ha uno specifico valore,

esempi:

map<string, string> user_pass;
map<string, int> user_socket;

accesso e modifica
user_pass["Federico Santoro"] = "1234";
string pass = user_pass["Federico Santoro"];

eliminazione e presenza sono un poco piu complicati in quanto si toccano gli iterator, ma stack overflow vi mostra come fare
se ve li scordate quindi tranquilli

eliminazione
auto iterator = user_pass.find("Federico Santoro");
user_pass.erase(iterator);

presenza o meno
if(user_pass.find("Federico Santoro") == user_pass.end()) {
    //non trovato
} else {
    //trovato
}

usate string, non char*, se no a essere comparati internamente sarà il puntatore, 
il che crea casini non piccoli, se dovete cambiare da stringa a puntatore basta:

char* c_string = string_instance.c_str();
string cpp_stirng = string(c_string);



#include <vector>

- vi serve una lista dinamica di elementi? allarga lo spazio in automatico
- vi serve costante ma vi seccate a tener traccia della posizione? ha un metodo .size(), in caso minore di un numero, non aggiungete
- volete una lista temporanea che poi viene pulita senza dovervi preoccupare di puntatori rompi scatole? fa al caso vostro

vector<int> v;

aggiunta elementi dinamica:
v.push_back(3142);

accesso modifica diretta //attenzione ad accessi non esistenti, comportamento non definito
v[3] = 10;
v[1]; 

stream:

for(auto element : v) {
    //fai roba con element
}

rimozione specifica:
ancora magia con gli iterator tramite la funzione erase, a differenza che si usa find di <algorithm>

rimozione a posizione:
// eliminazione elemento 6
v.erase (v.begin()+5);

rimozione totale:
v.clear();

*/