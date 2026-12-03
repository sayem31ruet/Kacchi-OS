/* ipc.h - Inter-process communication (message passing) for kacchiOS
 *
 * Owner : 2203142
 *
 * Every process has a bounded mailbox (circular queue) of IPC_QUEUE_LEN
 * messages. A message is one 32-bit word plus the sender's pid.
 *
 *   send(pid, msg)      non-blocking. Fails if the mailbox is full or the
 *                       target is not alive. If the receiver is WAITING
 *                       it is made READY again.
 *   receive(&from)      blocking. If the mailbox is empty the caller goes
 *                       CURRENT -> WAITING and the scheduler runs someone
 *                       else until a message arrives.
 *   try_receive(...)    non-blocking version of receive.
 */
#ifndef IPC_H
#define IPC_H

#include "types.h"

#define IPC_QUEUE_LEN  8

#define IPC_OK         0
#define IPC_EINVAL    -1          /* bad pid / dead process   */
#define IPC_EFULL     -2          /* receiver's mailbox full  */
#define IPC_EEMPTY    -3          /* nothing to receive       */

typedef struct {
    int      from;
    uint32_t data;
} message_t;

void     ipc_init(void);
void     ipc_reset(int pid);                     /* empty a mailbox      */
int      send(int pid, uint32_t msg);
uint32_t receive(int* from);                     /* blocks               */
int      try_receive(uint32_t* msg, int* from);
int      ipc_pending(int pid);                   /* messages waiting     */
void     ipc_print(void);

#endif
