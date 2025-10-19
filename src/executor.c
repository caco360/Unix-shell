#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/fcntl.h>
#include "parser.h"
#include <string.h>


#define MAX_JOBS 64

struct job{        //store jobs/processes 
    pid_t pid;
    char  cmd[256];
    int   done; //0: running, 1: done
};
static struct job job_table[MAX_JOBS]; //array of jobs.
static int job_count = 0;

static void add_job(pid_t pid, char**args){
    if (job_count >= MAX_JOBS)
        return;

    //update array    
    job_table[job_count].pid=pid;
    job_table[job_count].done=0;
    job_table[job_count].cmd[0]='\0'; //null

    for (int i = 0; args && args[i] && i <10; i++) {
        //these lines fill cmd: ex: { "echo", "hello", "world", NULL } ->echo hello world  
        strncat(job_table[job_count].cmd, args[i],
                sizeof(job_table[job_count].cmd) - strlen(job_table[job_count].cmd) - 2);
        strncat(job_table[job_count].cmd, " ",
                sizeof(job_table[job_count].cmd) - strlen(job_table[job_count].cmd) - 1);
    }
    job_count++;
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
int execute_command(char* cmd, char** args, int in, int out, int bg) { //execute command when there is no pipes
   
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


        execvp(cmd, args); //run process stored in cmd 
        perror(cmd);   
        _exit(127);
    }

    //PARENT
    if(pid>0){
    if(bg){      //dont wait and store job in array  
        add_job(pid,args);
        printf("[bg] started pid=%d: %s\n", (int)pid, cmd);
        return 0;
    }
    else{      //if bg==0, wait child  
        int status;
        waitpid(pid,&status,0);
    }
    }

    return EXIT_SUCCESS;
}

int execute_pipeline(char ***seq,int n, int in, int out, int bg){ //execute command with pipeline 
    int previous_read=-1;
    pid_t *pids = calloc(n, sizeof(pid_t));//store child pid's for wait
    for(int i=0;i<n;i++){  //loop for each stage
        int fd[2];   //file descriptor array for pipe

        //create pipe exept last stage
        if(i<n-1){
            if(pipe(fd)==-1){  
                perror("pipe error");
                if (previous_read >= 0) close(previous_read);
                if (in  >= 0) close(in);
                if (out >= 0) close(out);
                free(pids);//free after calloc
                return 0;
            }
        }

        pid_t pid= fork();

        if(pid<0){
            perror("fork error");
            if (previous_read >= 0) close(previous_read);
            if (fd[0] >= 0) close(fd[0]);
            if (fd[1] >= 0) close(fd[1]);
            if (in  >= 0) close(in);
            if (out >= 0) close(out);
            free(pids);
            return 0;
        }
        
        if(pid==0){//child
            if(i>0){//if not first stage
                if(dup2(previous_read,STDIN_FILENO)<0) {perror("dup2 error");  _exit(1);}
            }
            else if(in>=0){
                if(dup2(in,STDIN_FILENO)<0) {perror("dup2 error");  _exit(1);}
            }

            if(i<n-1){//if not last stage
                if(dup2(fd[1],STDOUT_FILENO)<0) {perror("dup2 error");  _exit(1);}
            }
            else if (out >= 0) {
                if (dup2(out, STDOUT_FILENO) < 0) { perror("dup2 error"); _exit(1); }
            }

            //close everything
            if (previous_read >= 0) close(previous_read);
            if (fd[0] >= 0) close(fd[0]);
            if (fd[1] >= 0) close(fd[1]);
            if (in  >= 0) close(in);
            if (out >= 0) close(out);

            execvp(seq[i][0], seq[i]);
            perror(seq[i][0]);
            _exit(127);
        }

        //parent
        pids[i]=pid;//store pid of child
        previous_read = (i < n - 1) ? fd[0] : -1;//if last stage previous_read=-1, else =fd[0]           
        if (fd[1] >= 0) close(fd[1]);
    }

    if (previous_read >= 0) close(previous_read);
    if (in  >= 0) close(in);
    if (out >= 0) close(out);

    if (bg) {
            // add last stage
            add_job(pids[n-1], seq[n-1]);
            free(pids);
            return 0;
        } 

        else {
            int status;
            for (int i = 0; i < n; i++) waitpid(pids[i], &status, 0);
            free(pids);
            return 0;
        }
    return EXIT_SUCCESS;
}

/**
 * @brief Executes a command pipeline.
 * @param l A pointer to a cmdline structure containing the parsed command.
 * @return 0 on success, or a non-zero value on error.
 */
int execute(struct cmdline *l){
    
    

    int i;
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

    if(num_seq==1){
        char**argv=l->seq[0];
        if (argv && argv[0] && strcmp(argv[0], "jobs") == 0) { //print jobs if jobs written 
            print_jobs();
            return EXIT_SUCCESS;
        }
        execute_command(argv[0], argv, fd_in, fd_out, l->bg);
        if (fd_in  >= 0) close(fd_in);
        if (fd_out >= 0) close(fd_out);
    }
   
    if(num_seq>=2){
        return execute_pipeline(l->seq,num_seq , fd_in, fd_out, l->bg);
    }

        
    /* Display each command of the pipe */
   /* for (i=0; l->seq[i]!=0; i++) {
        char **cmd = l->seq[i];
        printf("seq[%d]: ", i);
        for (j=0; cmd[j]!=0; j++) {
            printf("'%s' ", cmd[j]);
        }
        printf("\n");
    }*/
    return EXIT_SUCCESS;
}
