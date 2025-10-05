#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/fcntl.h>
#include "parser.h"
#include <string.h>


#define MAX_JOBS 64

struct job{
    pid_t pid;
    char  cmd[256];
    int   done; //0: running, 1: done
};
static struct job job_table[MAX_JOBS];
static int job_count = 0;

static void add_job(pid_t pid, char**args){
    if (job_count >= MAX_JOBS)
        return;

    job_table[job_count].pid=pid;
    job_table[job_count].done=0;
    job_table[job_count].cmd[0]='\0'; //null

    for (int i = 0; args && args[i] && i <10; i++) {
        strncat(job_table[job_count].cmd, args[i],
                sizeof(job_table[job_count].cmd) - strlen(job_table[job_count].cmd) - 2);
        strncat(job_table[job_count].cmd, " ",
                sizeof(job_table[job_count].cmd) - strlen(job_table[job_count].cmd) - 1);
    }
    job_count++;
} 

static void job_done(pid_t pid){
    for(int i=0;i<job_count;i++){
        if(job_table[i].pid==pid){
            job_table[i].done=1;
            break;
        }
    }
}

static void print_jobs(){
    for(int i=0;i<job_count;i++){
        int status;
        if (!job_table[i].done) {
            pid_t r = waitpid(job_table[i].pid, &status, WNOHANG);
            if (r > 0)
                job_table[i].done = 1;
        }
        printf("Process: %s\n Pid: %d\t Status: %s\n", job_table[i].cmd, job_table[i].pid, job_table[i].done ? "DONE" : "RUNNING");
    }
}


/**
 * @brief Executes a single, simple command in another process
 * @param cmd
 * @param args
 * @param in
 * @param out
 * @param bg
 * @return
 */
int execute_command(char* cmd, char** args, int in, int out, int bg) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return EXIT_FAILURE;
    }

    // CHILD
    if (pid == 0) {
        if(in>=0){
            if(dup2(in,STDIN_FILENO)<0) {
            perror("dup2 error");
            _exit(1);
        }
            close(in);
        }
        if(out>=0){
            if(dup2(out,STDOUT_FILENO)<0){ 
                perror("dup2 error");
                _exit(1);
            }
            close(out);
        }


        execvp(args[0], args);
        perror(args[0]);   
        _exit(127);
    }

    //PARENT
    if(pid>0){
    if(bg){
        add_job(pid,args);
        printf("[bg] started pid=%d: %s\n", (int)pid, args[0]);
        return 0;
    }
    else{
        int status;
        waitpid(pid,&status,0);
    }
    }

    return EXIT_SUCCESS;
}

/**
 * @brief Executes a command pipeline.
 * @param l A pointer to a cmdline structure containing the parsed command.
 * @return 0 on success, or a non-zero value on error.
 */
int execute(struct cmdline *l){
    
    

    printf("TODO: Execute the command\n");
    int i,j;
    int fd_in = -1, fd_out = -1;
    if (l->in){
        fd_in=open(l->in,O_RDONLY);//open file read only
        if(fd_in<0){
            perror(l->in);
            return 0;
        } 
    } 
    if (l->out){
        fd_out=open(l->out,O_WRONLY|O_CREAT,0644);//open file write only, and allowed to create file
        if(fd_out<0){
            perror(l->out);
            return 0;
        }
        
        if(ftruncate(fd_out,0)<0){
        perror("ftruncate");
        if (fd_in  >= 0) close(fd_in);
        if (fd_out >= 0) close(fd_out);
        return 0;
    }
    }

    
    if (l->bg) printf("background (&)\n");

    int num_seq=0;//counts number of sequences
    if(l->seq){
       for (i=0; l->seq[i]!=0; i++) num_seq++; 
    }
    if(num_seq==0) return EXIT_SUCCESS;

    
        char**argv=l->seq[0];

        if (argv && argv[0] && strcmp(argv[0], "jobs") == 0) {
        print_jobs();
        return EXIT_SUCCESS;
        }

        execute_command(NULL, argv, fd_in, fd_out, l->bg);
        if (fd_in  >= 0) close(fd_in);
        if (fd_out >= 0) close(fd_out);

    /* Display each command of the pipe */
    for (i=0; l->seq[i]!=0; i++) {
        char **cmd = l->seq[i];
        printf("seq[%d]: ", i);
        for (j=0; cmd[j]!=0; j++) {
            printf("'%s' ", cmd[j]);
        }
        printf("\n");
    }
    return EXIT_SUCCESS;
}
