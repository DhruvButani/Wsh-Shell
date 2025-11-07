#include "wsh.h"
// #include "dynamic_array.h"
#include "utils.h"
#include "hash_map.h"

#include <stdio.h>
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <ctype.h>
#include <unistd.h>

int rc;
HashMap *alias_hm = NULL;
static FILE *current_batch_file = NULL;

/***************************************************
 * Helper Functions
 ***************************************************/
/**
 * @Brief Free any allocated global resources
 */
void wsh_free(void)
{
  // Free any allocated resources here
  if (alias_hm != NULL) { hm_free(alias_hm); alias_hm = NULL; }
}

/**
 * @Brief Cleanly exit the shell after freeing resources
 *
 * @param return_code The exit code to return
 */
void clean_exit(int return_code)
{
  if (current_batch_file) {
    fclose(current_batch_file);
    current_batch_file = NULL;
  }
  wsh_free();
  exit(return_code);
}

/**
 * @Brief Print a warning message to stderr and set the return code
 *
 * @param msg The warning message format string
 * @param ... Additional arguments for the format string
 */
void wsh_warn(const char *msg, ...)
{
  va_list args;
  va_start(args, msg);

  vfprintf(stderr, msg, args);
  va_end(args);
  rc = EXIT_FAILURE;
}

/**
 * @Brief Main entry point for the shell
 *
 * @param argc Number of arguments
 * @param argv Array of argument strings
 * @return
 */
int main(int argc, char **argv)
{
  alias_hm = hm_create();

  setenv("PATH", "/bin", 1);
  if (argc > 2)
  {
    wsh_warn(INVALID_WSH_USE);
    return EXIT_FAILURE;
  }
  switch (argc)
  {
    case 1:
      interactive_main();
      break;
    case 2:
      rc = batch_main(argv[1]);
      break;
    default:
      break;
  }
  wsh_free();
  return rc;
}

/***************************************************
 * Modes of Execution
 ***************************************************/

/**
 * @Brief Interactive mode: print prompt and wait for user input
 * execute the given input and repeat
 */
void interactive_main(void)
{

  char line[MAX_LINE];
  DynamicArray* history = da_create(32);
    
  while(1) {
    
    int n = write(STDOUT_FILENO, PROMPT, strlen(PROMPT));
    if(n < 0) perror("write");

    //get user input
    if(!fgets(line, sizeof(line), stdin)) {
      if(feof(stdin)) { 
        da_free(history);
        clean_exit(EXIT_SUCCESS); 
      }
      wsh_warn("fgets error\n");
      continue;
    }

    //input execution logic
    execute_line(line, history);
    
  } 

}

/**
 * @Brief Batch mode: read commands from script file line by line
 * execute each command and repeat until EOF
 *
 * @param script_file Path to the script file
 * @return EXIT_SUCCESS(0) on success, EXIT_FAILURE(1) on error
 */

int batch_main(const char *script_file)
{

  FILE* file = fopen(script_file, "r");

  if(file == NULL) {
      perror("fopen");
      return EXIT_FAILURE;
  }
  current_batch_file = file;

  char line[MAX_LINE];
  DynamicArray* history = da_create(32);

  while(fgets(line, sizeof(line), file)) {
      execute_line(line, history);
  }

  fclose(file);
  current_batch_file = NULL;
  da_free(history);

  return rc;

}



/***************************************************
 * Execution Helpers
 ***************************************************/



/**
 * @Brief Parse and execute a single command line (interactive or batch).
 * Handles alias expansion, built-in commands (exit, alias, unalias, which,
 * path, cd, history), and executing external commands found in PATH or via
 * an absolute/relative path. Detects pipelines and delegates to
 * `pipeline()` when a '|' is present. Also manages adding the command to
 * history when appropriate.
 *
 * Side effects:
 * - May modify the global return code `rc` on errors or success.
 * - May call `clean_exit()` (for the `exit` built-in).
 * - May update the `alias_hm` HashMap via `alias`/`unalias` built-ins.
 * - May append the raw input line to `history` via `da_put()`.
 *
 * @param line    The raw input line to parse and execute (may contain trailing newline).
 * @param history Pointer to the DynamicArray used to store command history.
 */
void execute_line(char* line, DynamicArray* history) {

  char* argv[MAX_ARGS];
  int argc = 0;

  int store_history_flag = (strlen(line)>1);

  //recieve parsed lines to argv
  parseline_no_subst(line, argv, &argc);


  //base arg check 
  if(argc < 0) {
    wsh_warn("Max Args exceeded\n");
    goto clean;
  }

  //empty line -> nothing to store
  if(argv[0] == NULL) {
    store_history_flag = 0;
    goto clean;
  }


  //if alias recognized -> expand
  char* alias_line = hm_get(alias_hm, argv[0]);

  if(alias_line != NULL) {

    //check alias expansion is too large with existing args
    char* alias_argv[MAX_ARGS];
    int alias_argc = 0;

    parseline_no_subst(alias_line, alias_argv, &alias_argc);

    int sum = alias_argc+(argc-1);

    if(sum >= MAX_ARGS) {
      for(int i = 0; i < alias_argc; i++) {
        free(alias_argv[i]);
      }

      wsh_warn("Max Args exceeded\n");
      goto clean;
    }

    //else -> reassign argv/argc with expanded alias
    free(argv[0]);
    int temp_argc = 0;

    for(int i = 0; i < alias_argc; i++) {
      argv[temp_argc++] = alias_argv[i];
    }
    for(int i = 1; i < argc; i++) {
      argv[temp_argc++] = argv[i];
    }

    argv[temp_argc] = NULL;
    argc = temp_argc;

    //potential empty expansion
    if(argc == 0) {
      goto clean;
    }
  }

  //BUILT IN COMMANDS:

  //EXIT:
  if(strcmp(argv[0], "exit") == 0) {

    //error if extra input
    if(argc > 1) {
      wsh_warn(INVALID_EXIT_USE);
      goto clean;
    }
    //clean exit -> rc not changed
    else {
      for(int i = 0; i<argc; i++) {
        free(argv[i]);
      }
      da_free(history);
      clean_exit(rc);
    }
  }

  rc = EXIT_SUCCESS;

  //PIPELINE:
  if(strchr(line, '|')) {
    fflush(stdout);
    pipeline(line);
  goto clean;
  }

  //ALIAS:
  if(strcmp(argv[0], "alias") == 0) {

    //no args -> print all aliases
    if(argc == 1) {
        hm_print_sorted(alias_hm);
        fflush(stdout);
        goto clean;
    }

    //incorrect usage -> error
    if(!((argc == 3 || argc == 4) && strcmp(argv[2], "=") == 0)) {
      wsh_warn(INVALID_ALIAS_USE);
      goto clean;
    }

    //correct usage -> store alias
    else {
      char* cmd = (argc == 4) ? argv[3] : "";
      hm_put(alias_hm, argv[1], cmd);
      goto clean;
      }
  }

  //UNALIAS:
  if(strcmp(argv[0], "unalias") == 0) {

    //improper format -> error
    if(argc != 2) {
      wsh_warn(INVALID_UNALIAS_USE);
      goto clean;
    }

    //else delete alias
    else {
      hm_delete(alias_hm, argv[1]);
      goto clean;
    }
  }


  //WHICH:
  if(strcmp(argv[0], "which") == 0) {

    //handle improper format
    if(argc != 2) {
      wsh_warn(INVALID_WHICH_USE);
      goto clean;
    }

    //check if input is an existing alias
    char* name = argv[1];
    char* alias = hm_get(alias_hm, name);
    if(alias) {
      printf(WHICH_ALIAS, name, alias);
      fflush(stdout);
      goto clean;
    }

    //check if input is an built in command
    if(strcmp(name,"exit")==0 || strcmp(name,"alias")==0 || strcmp(name,"unalias")==0 ||
      strcmp(name,"which")==0 || strcmp(name,"path")==0 || strcmp(name,"cd")==0 ||
      strcmp(name,"history")==0) {

      printf(WHICH_BUILTIN, name);
      fflush(stdout);
      goto clean;
    }

    //check if input is an executable file in cwd
    if(access(name, X_OK) == 0) {
      printf(WHICH_EXTERNAL, name, name);
      fflush(stdout);
      goto clean;
    }

    //check if input is an executable file in PATH 
    char* path = getenv("PATH");
    if(path) {
      char* temp = strdup(path);
      char* dir = strtok(temp, ":");

      while(dir) {
        char buffer[strlen(dir)+strlen(name)+2];
        snprintf(buffer, sizeof(buffer), "%s/%s", dir, name);

        if(access(buffer, X_OK) == 0) {
          printf(WHICH_EXTERNAL, name, buffer);
          fflush(stdout);
          free(temp);
          goto clean;
        }
        dir = strtok(NULL, ":");
      }
      free(temp);
    }

    //else -> not found
    printf(WHICH_NOT_FOUND, name);
    fflush(stdout);
    goto clean;
  }

  //PATH:
  if(strcmp(argv[0], "path") == 0) {

    //no args -> print existing path
    if(argc == 1) {
      char* path = getenv("PATH");

      if(path != NULL) {
        printf("%s\n", path);
        fflush(stdout);
        goto clean;
      }
    }

    //else -> set new path
    if(argc == 2) {
      setenv("PATH", argv[1], 1);
      goto clean;
    }

    //improper format -> error
    wsh_warn(INVALID_PATH_USE);
    goto clean;
  }


  //CD:
  if(strcmp(argv[0], "cd") == 0) {

    //improper format -> error
    if(argc > 2) {
      wsh_warn(INVALID_CD_USE);
      goto clean;
    }

    //change current dir to target or home accordingly
    //handle any errors appropriately
    char* target = NULL;

    if(argc == 1) {
      target = getenv("HOME");

      if(target == NULL) {
        wsh_warn(CD_NO_HOME);
        goto clean;
      }
    }
    else {
      target = argv[1];
    }
    if(chdir(target) != 0) {
      perror("cd");
      goto clean;
    }
    goto clean;

  }


  //HISTORY:
  if(strcmp(argv[0], "history") == 0) {
    
    //flush history to stdout
    if(argc == 1) {
      da_print(history);
      fflush(stdout);
      goto clean;
    }

    //if proper n provided -> print nth command
    //else -> appropriate error
    if(argc == 2) {

      char* end = NULL;
      size_t index = strtol(argv[1], &end, 10);

      if(*end !='\0' || index<1 || index>(history->size)) {
        wsh_warn(HISTORY_INVALID_ARG);
        goto clean;
      }

      printf("%s", da_get(history,index-1));
      fflush(stdout);
      goto clean;
    }

    wsh_warn(INVALID_HISTORY_USE);
    goto clean;

  }



  // NON-BUILT IN COMMANDS:

  //Our path is relative
  if(argv[0][0] == '.' || argv[0][0] == '/') {

    //get path for executable
    int success = 0;
    if(access(argv[0], X_OK) == 0) {
      success = 1;

      //execute within child process via fork/exec/wait
      pid_t pid = fork();
      if(pid<0) {
        perror("fork");
      }
      else if(pid == 0) {
        execv(argv[0], argv);
        perror("execv");
      }
      else {
        wait(NULL);
      }
    }

    //else -> error
    if(success == 0) {
      wsh_warn(CMD_NOT_FOUND, argv[0]);
      goto clean;
    }

  }

  //Our command requires absolute path
  else {

    //check each dir in PATH for executable
    char* path = getenv("PATH");
    if(path == NULL || strlen(path) == 0) {
      wsh_warn(EMPTY_PATH);
      goto clean;
    }

    char* pathTemp = strdup(path);
    if(!pathTemp) {
      perror("strdup");
      goto clean;
    }

    char* dir = strtok(pathTemp, ":");
    int success = 0;

    while(dir != NULL) {

      int n = strlen(dir) + strlen(argv[0]) + 2; 
      char cmd[n];
      snprintf(cmd,n,"%s/%s", dir, argv[0]);


      if(access(cmd, X_OK) == 0) {

        //execute within child process via fork/exec/wait
        pid_t pid = fork();
        if(pid<0) {
          perror("fork");
        }
        else if(pid == 0) {
          execv(cmd, argv);
          perror("execv");
        }
        else {
          wait(NULL);
        }

        success = 1;
        break;

      }
      dir = strtok(NULL, ":");
    }

    free(pathTemp);

    //else -> error
    if(success == 0) {
      wsh_warn(CMD_NOT_FOUND, argv[0]);
    }
  }

// clean logic
  clean:
    if(store_history_flag) {
      da_put(history, line);
    }
    for(int i = 0; i<argc;i++) {
      free(argv[i]);
  }
}

/**
 * @Brief Execute a pipeline described by a command line containing '|' separators.
 * Splits the input `line` into pipeline segments, sets up pipes between
 * stages, forks child processes for each stage, and connects stdin/stdout
 * appropriately using `dup2`. Each segment is parsed with
 * `parseline_no_subst` and executed with `execvp` in the child. Parent
 * waits for all children to finish and performs cleanup of file descriptors
 * and allocated memory.
 *
 * Error handling:
 * - Reports and returns on allocation, pipe, or fork failures.
 * - If a stage's parsing yields no argv[0], the child exits with failure.
 *
 * @param line The pipeline command line (may contain trailing newline).
 */
void pipeline(char* line) {
  
    char* segments[MAX_ARGS];
    char* temp = strdup(line);
    int count = 0;

    if(temp == NULL) {
      perror("strdup");
      return;
    }

    //split cmds by pipeline -> trim spaces
    char* tok = strtok(temp, "|");

    while(tok != NULL) {

      //trim leading/trailing spaces
      while(*tok && (*tok == ' ')) {
        tok++;
      }

      char* end = tok + strlen(tok);
      while(end>tok && (*(end - 1) == ' ')) {
        *(--end) = '\0';
      }

      //reject empty stage -> error
      if(*tok == '\0') {
        wsh_warn(EMPTY_PIPE_SEGMENT);
        goto cleanup;
      }

      segments[count] = strdup(tok);

      if(!segments[count]) {
        perror("strdup");
        goto cleanup;
      }

      count++;
      tok = strtok(NULL, "|");
    }
    
    free(temp);
    temp = NULL;
    
    //not enough commands to form a pipeline
    if(count<2) {
      goto cleanup;
    }

    pid_t pids[MAX_ARGS];
    int prev = -1;


    //launch each stage
    for(int i = 0; i < count; i++) {

      int pipeArr[2] = {-1,-1};
  
      //create pipe if not last stage
      if(i < count-1) {

        if(pipe(pipeArr) < 0) {
          perror("pipe");

          if(prev != -1) {
            close(prev);
          }
          goto cleanup;
        }
      }

      //create child process
      pid_t pid = fork();

      if(pid < 0) {
        perror("fork");

        if(pipeArr[0] != -1) {
          close(pipeArr[0]);
        }

        if(pipeArr[1] != -1) {
          close(pipeArr[1]);
        }

        if(prev != -1) {
          close(prev);
        }

        goto cleanup;
      }

      if(pid == 0) {
        
        //redirect stdin from previous stage
        if(prev != -1) {
          if(dup2(prev, STDIN_FILENO)<0) {
            perror("dup2");
            _exit(EXIT_FAILURE);
          }
        }

        //redirect stdout to next stage
        if(pipeArr[1] != -1) {
          if(dup2(pipeArr[1], STDOUT_FILENO)<0) {
            perror("dup2");
            _exit(EXIT_FAILURE);
          }
        }

        //close inherited descriptors no longer needed
        if(prev != -1) {
          close(prev);
        }

        if(pipeArr[0] != -1) {
          close(pipeArr[0]);
        }

        if(pipeArr[1] != -1) {
          close(pipeArr[1]);
        }

        //parse segment for exec call
        char* argv[MAX_ARGS];
        int argc = 0;

        parseline_no_subst(segments[i], argv, &argc);
        
        if(argv[0] == NULL) {
          _exit(EXIT_FAILURE);
        }
        
        execvp(argv[0], argv);

        wsh_warn(CMD_NOT_FOUND, argv[0]);
        _exit(EXIT_FAILURE);

      }

      pids[i] = pid;

      //parent -> close write end/carry read end
      if(prev != -1) {
        close(prev);
      }

      if(pipeArr[1] != -1) {
        close(pipeArr[1]);
      }

      prev = pipeArr[0];

      //free segment
      free(segments[i]);
      segments[i] = NULL;
    }

    //wait for all children to finish -> check for errors
    if(prev != -1) {
      close(prev);
    }
    for(int i = 0; i < count; i++) {
      waitpid(pids[i], NULL, 0);
    }

cleanup:

    if(temp) {
      free(temp);
    }

    for(int i = 0; i < count; i++) {
      if(segments[i]) {
        free(segments[i]);
      }
    }
}




/***************************************************
 * Parsing
 ***************************************************/

/** 
 * @Brief Parse a command line into arguments without doing
 * any alias substitutions.
 * Handles single quotes to allow spaces within arguments.
 *
 * @param cmdline The command line to parse
 * @param argv Array to store the parsed arguments (must be preallocated)
 * @param argc Pointer to store the number of parsed arguments
 */
void parseline_no_subst(const char *cmdline, char **argv, int *argc)
{
  if (!cmdline)
  {
    *argc = 0;
    argv[0] = NULL;
    return;
  }
  char *buf = strdup(cmdline);
  if (!buf)
  {
    perror("strdup");
    clean_exit(EXIT_FAILURE);
  }
  /* Replace trailing newline with space */
  const size_t len = strlen(buf);
  if (len > 0 && buf[len - 1] == '\n')
    buf[len - 1] = ' ';
  else
  {
    char *new_buf = realloc(buf, len + 2);
    if (!new_buf)
    {
      perror("realloc");
      free(buf);
      clean_exit(EXIT_FAILURE);
    }
    buf = new_buf;
    strcat(buf, " ");
  }

  int count = 0;
  char *p = buf;
  while (*p && *p == ' ')
    p++; /* skip leading spaces */

  while (*p)
  {
    char *token_start = p;
    char *token = NULL;
    if (*p == '\'')
    {
      token_start = ++p;
      token = strchr(p, '\'');
      if (!token)
      {
        /* Handle missing closing quote - Print `Missing closing quote` to stderr */
        wsh_warn(MISSING_CLOSING_QUOTE);
        free(buf);
        for (int i = 0; i < count; i++) free(argv[i]);
        *argc = 0;
        argv[0] = NULL;
        return;
      }
      *token = '\0';
      p = token + 1;
    }
    else
    {
      token = strchr(p, ' ');
      if (!token)
        break;
      *token = '\0';
      p = token + 1;
    }
    argv[count] = strdup(token_start);
    if (!argv[count]) {
      perror("strdup");
      for (int i = 0; i < count; i++) free(argv[i]);
      free(buf);
      clean_exit(EXIT_FAILURE);
    }
    count++;
    while (*p && (*p == ' '))
      p++;
  }
  argv[count] = NULL;
  *argc = count;
  free(buf);
}
