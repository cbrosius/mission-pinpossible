#ifndef DNS_SERVER_H
#define DNS_SERVER_H

#include <stdbool.h>

/**
 * @brief Start the DNS server to redirect all queries to the local AP IP
 * 
 * @return true if started successfully 
 */
bool dns_server_start(void);

/**
 * @brief Stop the DNS server
 */
void dns_server_stop(void);

#endif // DNS_SERVER_H
