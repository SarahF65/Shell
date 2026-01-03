/*
 * CS252: Shell project
 *
 * Template file.
 * You will need to add more code here to execute the command table.
 *
 * NOTE: You are responsible for fixing any bugs this code may have!
 *
 * DO NOT PUT THIS PROJECT IN A PUBLIC REPOSITORY LIKE GIT. IF YOU WANT 
 * TO MAKE IT PUBLICALLY AVAILABLE YOU NEED TO REMOVE ANY SKELETON CODE 
 * AND REWRITE YOUR PROJECT SO IT IMPLEMENTS FUNCTIONALITY DIFFERENT THAN
 * WHAT IS SPECIFIED IN THE HANDOUT. WE OFTEN REUSE PART OF THE PROJECTS FROM  
 * SEMESTER TO SEMESTER AND PUTTING YOUR CODE IN A PUBLIC REPOSITORY
 * MAY FACILITATE ACADEMIC DISHONESTY.
 */

#include <cstdio>
#include <cstdlib>

#include <iostream>

#include "command.hh"
#include "shell.hh"

#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include <limits.h>


extern "C" {
    char* subshell_eval(const char* cmd);
}

extern "C" char* subshell_eval(const char* cmd) {
    if (!cmd) return nullptr;

    int pin[2], pout[2];
    if (pipe(pin) < 0 || pipe(pout) < 0) {
        perror("pipe");
        return strdup("");
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(pin[0]); close(pin[1]); 
        close(pout[0]); close(pout[1]);
        return strdup("");
    } else if (pid == 0) {
        // Child
        if (dup2(pin[0], STDIN_FILENO) < 0) { perror("dup2"); _exit(1); }
        if (dup2(pout[1], STDOUT_FILENO) < 0) { perror("dup2"); _exit(1); }
        if (dup2(pout[1], STDERR_FILENO) < 0) { perror("dup2"); _exit(1); }
        close(pin[0]); close(pin[1]);
        close(pout[0]); close(pout[1]);

        execl("/proc/self/exe", "/proc/self/exe", (char*)NULL);
        perror("execl");
        _exit(127);
    }

    // Parent
    close(pin[0]);        // parent writes to pin[1]
    close(pout[1]);       // parent reads from pout[0]

    std::string writebuf = std::string(cmd) + "\n";
    const char* wb = writebuf.c_str();
    ssize_t to_write = (ssize_t)writebuf.size();
    while (to_write > 0) {
        ssize_t w = write(pin[1], wb, to_write);
        if (w < 0) {
            if (errno == EINTR) continue;
            perror("write to child");
            break;
        }
        wb += w;
        to_write -= w;
    }
    // close write-end so child sees EOF
    close(pin[1]);

    std::string output;
    char buf[4096];
    ssize_t n;
    while ((n = read(pout[0], buf, sizeof(buf))) > 0) {
        output.append(buf, buf + n);
    }
    if (n < 0 && errno != EINTR) {
        perror("read from child");
    } 
    close(pout[0]);

    int status = 0;
    waitpid(pid, &status, 0);

    // Trim trailing newlines/spaces
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r' || output.back() == ' '))
        output.pop_back();

    // Convert internal newlines to spaces (so words are separated)
    for (char &ch : output) if (ch == '\n' || ch == '\r') ch = ' ';

    // Guarantee a trailing space (helps token splitting between last token and following text)
    if (!output.empty()) output.push_back(' ');

    return strdup(output.c_str());
}

// shell path
void shell_path_func() {
    char resolved_path[PATH_MAX];

    if (realpath("/proc/self/exe", resolved_path)) {
      shell_path = resolved_path;
    } else {
      shell_path = "/proc/self/exe";
    }

    setenv("SHELL", shell_path.c_str(), 1);
}

size_t find_matching_paren(const std::string &s, size_t start) {
    if (start + 1 >= s.size()) return std::string::npos;
    if (s[start] != '$' || s[start+1] != '(') return std::string::npos;
    size_t depth = 0;
    for (size_t i = start; i < s.size(); ++i) {
        if (s[i] == '(') depth++;
        else if (s[i] == ')') {
            depth--;
            if (depth == 0) return i;
        }
    }
    return std::string::npos; // no match
}

char* subshell_eval_trimmed(const char* cmd) {
    char* output = subshell_eval(cmd);
    if (!output) return nullptr;

    // Remove trailing spaces and newlines
    size_t len = strlen(output);
    while (len > 0 && (output[len-1] == ' ' || output[len-1] == '\n' || output[len-1] == '\r')) {
        output[len-1] = '\0';
        len--;
    }
    return output; // must be freed after use
}


Command::Command() {
    // Initialize a new vector of Simple Commands
    _simpleCommands = std::vector<SimpleCommand *>();

    _outFile = NULL;
    _inFile = NULL;
    _errFile = NULL;
    _background = false;
    _append = false;
}

// Expand $VAR or ${VAR} in a string
std::string expand_env(const std::string &arg) {
    if (arg.empty()) return arg;

    std::string result;
    size_t i = 0;

    while (i < arg.size()) {
        // Look for a variable start sequence
        if (arg[i] == '$' && i + 1 < arg.size() && arg[i + 1] == '{') {
            size_t end = arg.find('}', i + 2);
            if (end == std::string::npos) {
                // No closing '}', treat literally
                result += arg[i++];
                continue;
            }

            std::string varname = arg.substr(i + 2, end - (i + 2));
            std::string value;

            // Handle special variables
            if (varname == "$") {
                value = std::to_string(shell_pid);
            } else if (varname == "?") {
                value = std::to_string(last_exit_status);
            } else if (varname == "!") {
                value = std::to_string(last_background_pid);
            } else if (varname == "_") {
                value = last_Arg;
            } else if (varname == "SHELL") {
                shell_path_func();
                value = shell_path;
            } else {
                const char* val = getenv(varname.c_str());
                if (val) value = val;
            }

            result += value;
            i = end + 1; // Move past '}'
        } else {
            result += arg[i++];
        }
    }

    return result;
}


void Command::insertSimpleCommand( SimpleCommand * simpleCommand ) {
    // add the simple command to the vector
    _simpleCommands.push_back(simpleCommand);
}

void Command::clear() {
    // deallocate all the simple commands in the command vector
    for (auto simpleCommand : _simpleCommands) {
        delete simpleCommand;
    }

    // remove all references to the simple commands we've deallocated
    // (basically just sets the size to 0)
    _simpleCommands.clear();

    if ( _outFile ) {
        delete _outFile;
        // handle double free of _errFile and _outFile
        if (_errFile == _outFile) {
            _errFile = NULL;
        }
        _outFile = NULL;
    }

    if ( _inFile ) {
        delete _inFile;
        _inFile = NULL;
    }

    if ( _errFile ) {
        delete _errFile;
        _errFile = NULL;
    }

    _background = false;
}

void Command::print() {
    printf("\n\n");
    printf("              COMMAND TABLE                \n");
    printf("\n");
    printf("  #   Simple Commands\n");
    printf("  --- ----------------------------------------------------------\n");

    int i = 0;
    // iterate over the simple commands and print them nicely
    for ( auto & simpleCommand : _simpleCommands ) {
        printf("  %-3d ", i++ );
        simpleCommand->print();
    }

    printf( "\n\n" );
    printf( "  Output       Input        Error        Background\n" );
    printf( "  ------------ ------------ ------------ ------------\n" );
    printf( "  %-12s %-12s %-12s %-12s\n",
            _outFile?_outFile->c_str():"default",
            _inFile?_inFile->c_str():"default",
            _errFile?_errFile->c_str():"default",
            _background?"YES":"NO");
    printf( "\n\n" );
}

void Command::execute() {
    // Don't do anything if there are no simple commands
    if ( _simpleCommands.size() == 0 ) {
        Shell::prompt();
        return;
    }

    // if (_simpleCommands.size() == 1 && 
    //     _simpleCommands[0]->_arguments.size() > 0 &&
    //     _simpleCommands[0]->_arguments[0]->compare("exit") == 0) {

    //     printf("\n Good bye!!\n\n");
    //     exit(0);
    // }

    if (_simpleCommands.size() == 1 &&
        *_simpleCommands[0]->_arguments[0] == "cd") {

        const char* path;
        if (_simpleCommands[0]->_arguments.size() > 1)  {
            path = expand_env(*_simpleCommands[0]->_arguments[1]).c_str();

            if (!path || *path == '\0') {
                path = _simpleCommands[0]->_arguments[1]->c_str();
            }
        } else {
            path = getenv("HOME");
        }

        if (chdir(path) != 0) {
            fprintf(stderr, "cd: can't cd to %s\n", path);
        }

        clear();
        Shell::prompt();
        return;
    }

    // if (_simpleCommands.size() == 1 &&
    //     *_simpleCommands[0]->_arguments[0] == "printenv") {

    //     extern char **environ;
    //     for (char **env = environ; *env != nullptr; env++) {
    //         printf("%s\n", *env);
    //     }

    //     clear();
    //     Shell::prompt();
    //     return;
    // }

    if (_simpleCommands.size() == 1 &&
        *_simpleCommands[0]->_arguments[0] == "setenv") {
        
        if (_simpleCommands[0]->_arguments.size() != 3) {
            fprintf(stderr, "Usage: setenv VAR VALUE\n");
        } else {
            const char *envname = _simpleCommands[0]->_arguments[1]->c_str();
            const char *envval = _simpleCommands[0]->_arguments[2]->c_str();
            setenv(envname,envval, 1);
        }

        clear();
        Shell::prompt();
        return;
    }

    if (_simpleCommands.size() == 1 &&
    *_simpleCommands[0]->_arguments[0] == "unsetenv") {

        if (_simpleCommands[0]->_arguments.size() != 2) {
            fprintf(stderr, "Usage: unsetenv VAR\n");
        } else {
            const char *envname = _simpleCommands[0]->_arguments[1]->c_str();
            if (unsetenv(envname) != 0) {
                perror("unsetenv");
            }
        }

        clear();
        Shell::prompt();
        return;
    }

    if (_simpleCommands.size() == 1 &&
        *_simpleCommands[0]->_arguments[0] == "source") {

        if (_simpleCommands[0]->_arguments.size() != 2) {
            fprintf(stderr, "Usage: source filename\n");
        } else {
            const char *filename = _simpleCommands[0]->_arguments[1]->c_str();
            std::ifstream infile(filename);
            if (!infile) {
                perror("source");
            } else {
                std::string line;
                while (std::getline(infile, line)) {
                    if (line.empty()) continue;

                    // Clear previous command state
                    Shell::_currentCommand.clear();

                    // Parse the line with proper quote handling
                    Command::_currentSimpleCommand = new SimpleCommand();
 
                    size_t i = 0;
                    while (i < line.length()) {
                        // Skip whitespace
                        while (i < line.length() && isspace(line[i])) i++;
                        if (i >= line.length()) break;

                        std::string token;

                        // Check for quoted string
                        if (line[i] == '"') {
                            i++; // skip opening quote
                            while (i < line.length() && line[i] != '"') {
                                if (line[i] == '\\' && i + 1 < line.length()) {
                                    i++; // skip backslash, take next char
                                }
                                token += line[i++];
                            }
                            if (i < line.length()) i++; // skip closing quote
                        } else if (line[i] == '\'') {
                            i++; // skip opening quote
                            while (i < line.length() && line[i] != '\'') {
                                token += line[i++];
                            }
                            if (i < line.length()) i++; // skip closing quote
                        } else {
                            // Regular token (no quotes)
                            while (i < line.length() && !isspace(line[i])) {
                                token += line[i++];
                            }
                        }

                        if (!token.empty()) {
                            Command::_currentSimpleCommand->insertArgument(new std::string(token));
                        }
                    }

                    // Insert the simple command into current command
                    if (Command::_currentSimpleCommand->_arguments.size() > 0) {
                        Shell::_currentCommand.insertSimpleCommand(Command::_currentSimpleCommand);
                        Shell::_currentCommand.execute();
                    } else {
                        delete Command::_currentSimpleCommand;
                    }
                }
            }
        }

        clear();
        Shell::prompt();
        return;
    }

    // Print contents of Command data structure
    // print();
    if (isatty(0)) {
      print();
    }

    // Add execution here
    // For every simple command fork a new process
    // Setup i/o redirection
    // and call exec

    std::vector<char*> argv;
    int fdin, fdout, fderr;
    int ret;

    // save default file descriptors
    int defaultin = dup( 0 );
    int defaultout = dup( 1 );
    int defaulterr = dup( 2 );

    // detect ambiguous output redirection
    // if (_simpleCommands.size() == 1 && _outFile && _append && false) {
    //     fprintf(stderr, "Ambiguous output redirect.\n");
    //     clear();
    //     Shell::prompt();
    //     return;
    // }

    // input redirection
    if (_inFile) {
        fdin = open(_inFile->c_str(), O_RDONLY);
        if (fdin < 0) {
            perror("open input file");
            dup2(defaultin, 0);
            dup2(defaultout, 1);
            dup2(defaulterr, 2);
            clear();
            Shell::prompt();
            return;
        }
    } else {
        fdin = dup(defaultin);
    }

    // error redirection
    if (_errFile) {
        fderr = open(_errFile->c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fderr < 0) {
            perror("open error file");
            clear();
            Shell::prompt();
            return;
        }
    } else {
        fderr = dup(defaulterr);
    }
 
    // loop over all simple commands
    for (size_t i = 0; i < _simpleCommands.size(); i++) {
        // redirect input 
        dup2(fdin, 0);
        close(fdin);

        // if last command, setup output to file if needed
        if (i == _simpleCommands.size() - 1) {
            if (_outFile) {
                int flags = O_WRONLY | O_CREAT;
                if (_append) {
                    flags |= O_APPEND;
                } else {
                    flags |= O_TRUNC;
                }
                fdout = open(_outFile->c_str(), flags, 0666);
                if (fdout < 0) {
                    perror("open");
                    clear();
                    Shell::prompt();
                    return;
                }
            } else {
                fdout = dup(defaultout);
            }
        } else {
            // not last command --> create a pipe
            int fdpipe[2];
            if (pipe(fdpipe) < 0) {
                perror("pipe");
                clear();
                Shell::prompt();
                return;
            }
            fdout = fdpipe[1];
            fdin = fdpipe[0];
        }

        dup2(fdout, 1);
        dup2(fderr, 2);
        close(fdout);

        // argv.clear();

        // get last argument
        // if (!_simpleCommands.empty()) {
        //     SimpleCommand* last_Cmd = _simpleCommands.back();
        //     if (!last_Cmd->_arguments.empty()) {
        //         last_Arg = *last_Cmd->_arguments.back();
        //     }
        // }

        foregroundRunning = true;
        ret = fork();
        // get background PID and exit status
        // if (!_background) {
        //     int status;
        //     waitpid(ret, &status, 0);
        //     if (WIFEXITED(status)) {
        //         last_exit_status = WEXITSTATUS(status);
        //     } else {
        //         last_exit_status = -1;
        //     }
        // } else {
        //     last_background_pid = ret;
        // }
        if (ret == 0) {
            // child

            // restore default Ctrl-C behavior for child
            struct sigaction sa;
            sa.sa_handler = SIG_DFL;
            sigemptyset(&sa.sa_mask);
            sa.sa_flags = 0;
            sigaction(SIGINT, &sa, NULL);

            // printenv
            if (!_simpleCommands[i]->_arguments.empty() && *_simpleCommands[i]->_arguments[0] == "printenv") {
                extern char ** environ;
                for (char **env = environ; * env; ++env) {
                    dprintf(1, "%s\n", *env);
                }
                exit(0);
            }

            // build argv for execvp
            for (auto &arg : _simpleCommands[i]->_arguments) {
                std::string s = *arg;
                s = expand_env(s);

                // subshell
                size_t pos;
                while ((pos = s.find("$(")) != std::string::npos) {

                    size_t end = find_matching_paren(s, pos);
                    if (end == std::string::npos) break;
                    std::string subcmd = s.substr(pos + 2, end - pos - 2);
                    char *result = subshell_eval_trimmed(subcmd.c_str());
                    std::string rep = result ? std::string(result) : std::string("");
                    if (result) free(result);
                    s.replace(pos, end - pos + 1, rep);
                }

                // If this was a pure subshell (entire arg was $(..)), split on whitespace
                if (!s.empty()) {
                    // Check if the original arg was just a subshell
                    bool was_pure_subshell = (arg->size() >= 3 && (*arg)[0] == '$' && (*arg)[1] == '(');

                    if (was_pure_subshell && s.find(' ') != std::string::npos) {
                        // Split on whitespace
                        std::istringstream iss(s);
                        std::string token;
                        while (iss >> token) {
                            argv.push_back(strdup(token.c_str()));
                        }
                    } else {
                        argv.push_back(strdup(s.c_str()));
                    }
                }
            }

            argv.push_back(nullptr);

            execvp(argv[0], argv.data());
            perror("execvp");
            exit(1);

        } else if (ret < 0) {
            perror("fork");
            clear();
            Shell::prompt();
            return;
        } else {
            // parent process
            if (!_background) {
                int status;
                waitpid(ret, &status, 0);
                if (WIFEXITED(status)) {
                    last_exit_status = WEXITSTATUS(status);
                } else {
                    last_exit_status = -1; // or some error code
                }
            } else {
                last_background_pid = ret;
            }

            SimpleCommand* finishedCmd = _simpleCommands[i];
            last_Arg = "";
            for (auto it = finishedCmd->_arguments.rbegin(); it != finishedCmd->_arguments.rend(); ++it) {
                std::string arg = **it;  // dereference pointer
                // Skip redirection operators
                if (arg == ">" || arg == ">>" || arg == "<" || arg == "2>" || arg == "2>>") continue;
                last_Arg = arg;
                break;
            }
        }
    }

    // restore original file descriptors 
    dup2(defaultin, 0);
    dup2(defaultout, 1);
    dup2(defaulterr, 2);

    close(defaultin);
    close(defaultout);
    close(defaulterr);
    close(fderr);


    if (!_background) {
        waitpid(ret, NULL, 0);
        foregroundRunning = false;
    }

    // Clear to prepare for next command
    clear();

    Shell::prompt();
}

SimpleCommand * Command::_currentSimpleCommand;
