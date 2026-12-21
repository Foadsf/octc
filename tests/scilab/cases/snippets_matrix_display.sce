// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","a=[0.1+0.2 0.7;1 1/3]")
try
a=[0.1+0.2 0.7;1 1/3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1/3 2;5.00000001 3]")
try
a=[1/3 2;5.00000001 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[2.5+1e-12 1;2 3]")
try
a=[2.5+1e-12 1;2 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1+1e-12;2]")
try
a=[1+1e-12;2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1+1e-12 2]")
try
a=[1+1e-12 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1/3+%i 2;1 2]")
try
a=[1/3+%i 2;1 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d\n"",1.5)")
try
mprintf("%d\n",1.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d\n"",3)")
try
mprintf("%d\n",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%i|%5d|%-5d|%05d\n"",3,4,5,6)")
try
mprintf("%i|%5d|%-5d|%05d\n",3,4,5,6)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%f %e %g\n"",1.5,1.5,1.5)")
try
mprintf("%f %e %g\n",1.5,1.5,1.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%s\n"",3)")
try
mprintf("%s\n",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%s\n"",""a"",""b"")")
try
mprintf("%s\n","a","b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d %d\n"",[1 2;3 4])")
try
mprintf("%d %d\n",[1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d\n"",[1 2;3 4])")
try
mprintf("%d\n",[1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%s %d\n"",[""a"";""b""],[1;2])")
try
mprintf("%s %d\n",["a";"b"],[1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%s %d\n"",""a"",[1;2])")
try
mprintf("%s %d\n","a",[1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""no newline"")")
try
mprintf("no newline")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""a\tb\\n%%\n"")")
try
mprintf("a\tb\\n%%\n")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%5.2f|%-8s|%8s|\n"",%pi,""ab"",""cd"")")
try
mprintf("%5.2f|%-8s|%8s|\n",%pi,"ab","cd")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%x %o %c %u\n"",255,8,""A"",7)")
try
mprintf("%x %o %c %u\n",255,8,"A",7)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d %s\n"",1)")
try
mprintf("%d %s\n",1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d\n"",%inf)")
try
mprintf("%d\n",%inf)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%f %d\n"",%nan,%nan)")
try
mprintf("%f %d\n",%nan,%nan)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%s\n"",%t)")
try
mprintf("%s\n",%t)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d\n"",int8(5))")
try
mprintf("%d\n",int8(5))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%g\n"",1e10)")
try
mprintf("%g\n",1e10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%.3g\n"",0.00001234)")
try
mprintf("%.3g\n",0.00001234)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d\n"",[])")
try
mprintf("%d\n",[])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""x\n"",1)")
try
mprintf("x\n",1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%s\n"",[""a"" ""b""])")
try
mprintf("%s\n",["a" "b"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%10.3e|\n"",12345.678)")
try
mprintf("%10.3e|\n",12345.678)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%+d % d\n"",5,5)")
try
mprintf("%+d % d\n",5,5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mprintf(""%d, "",[1 2 3])")
try
mprintf("%d, ",[1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=msprintf(""%d-%d"",1,2)")
try
x=msprintf("%d-%d",1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=msprintf(""%d\n"",[1;2;3])")
try
x=msprintf("%d\n",[1;2;3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=msprintf(""a\nb"")")
try
x=msprintf("a\nb")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sprintf(""%d"",5)")
try
x=sprintf("%d",5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","printf(""%d\n"",5)")
try
printf("%d\n",5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mfprintf(6,""%d\n"",7)")
try
mfprintf(6,"%d\n",7)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=string([1.5 2;1/3 1e6])")
try
x=string([1.5 2;1/3 1e6])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcat([""a"" ""b"" ""c""])")
try
x=strcat(["a" "b" "c"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcat([""a"" ""b"" ""c""],"","")")
try
x=strcat(["a" "b" "c"],",")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcat([""a"" ""b"";""c"" ""d""],""-"",""r"")")
try
x=strcat(["a" "b";"c" "d"],"-","r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcat([""a"" ""b"";""c"" ""d""],""-"",""c"")")
try
x=strcat(["a" "b";"c" "d"],"-","c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strsplit(""a,b,c"","","")")
try
x=strsplit("a,b,c",",")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strsplit(""abc"")")
try
x=strsplit("abc")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strsplit(""abcd"",2)")
try
x=strsplit("abcd",2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=tokens(""a b  c"")")
try
x=tokens("a b  c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=tokens(""a,b,c"","","")")
try
x=tokens("a,b,c",",")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strsubst(""hello world"",""o"",""0"")")
try
x=strsubst("hello world","o","0")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strindex(""banana"",""a"")")
try
x=strindex("banana","a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strindex(""banana"",[""a"" ""n""])")
try
x=strindex("banana",["a" "n"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=part(""hello"",2:3)")
try
x=part("hello",2:3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=part(""hello"",[1 1 9])")
try
x=part("hello",[1 1 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=part([""abc"";""de""],1:2)")
try
x=part(["abc";"de"],1:2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=part(""hello"",$:-1:1)")
try
x=part("hello",$:-1:1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=convstr(""HeLLo"",""u"")")
try
x=convstr("HeLLo","u")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=convstr(""HeLLo"")")
try
x=convstr("HeLLo")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=stripblanks(""  ab "")")
try
x=stripblanks("  ab ")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strrev(""abc"")")
try
x=strrev("abc")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ascii(""AB"")")
try
x=ascii("AB")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ascii([72 105])")
try
x=ascii([72 105])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=code2str([1 2 3])")
try
x=code2str([1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=length("""")")
try
x=length("")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isempty("""")")
try
x=isempty("")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isempty([])")
try
x=isempty([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcmp(""a"",""b"")")
try
x=strcmp("a","b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcmp(""a"",""a"")")
try
x=strcmp("a","a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcmpi(""A"",""a"")")
try
x=strcmpi("A","a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=grep([""abc"" ""xbz"" ""q""],""b"")")
try
x=grep(["abc" "xbz" "q"],"b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=regexp(""abc123"",""/[0-9]+/"")")
try
x=regexp("abc123","/[0-9]+/")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b,c]=regexp(""abc123"",""/[0-9]+/"")")
try
[a,b,c]=regexp("abc123","/[0-9]+/")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strtod(""3.14abc"")")
try
x=strtod("3.14abc")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[x,r]=strtod(""3.14abc"")")
try
[x,r]=strtod("3.14abc")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strtok(""a b c"","" "")")
try
x=strtok("a b c"," ")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=justify([""a"";""bbb""],""r"")")
try
x=justify(["a";"bbb"],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=justify([""a"";""bbb""],""c"")")
try
x=justify(["a";"bbb"],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isalphanum(""a1_"")")
try
x=isalphanum("a1_")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isdigit(""a1"")")
try
x=isdigit("a1")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isletter(""a1"")")
try
x=isletter("a1")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=emptystr(2,2)")
try
x=emptystr(2,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=blanks(3)")
try
x=blanks(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strncpy(""hello"",3)")
try
x=strncpy("hello",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strstr(""hello"",""l"")")
try
x=strstr("hello","l")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strrchr(""hello"",""l"")")
try
x=strrchr("hello","l")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=dec2bin(5)")
try
x=dec2bin(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=dec2hex(255)")
try
x=dec2hex(255)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=hex2dec(""FF"")")
try
x=hex2dec("FF")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bin2dec(""101"")")
try
x=bin2dec("101")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=dec2base(10,3)")
try
x=dec2base(10,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sci2exp([1 2;3 4])")
try
x=sci2exp([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sci2exp(""a"")")
try
x=sci2exp("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sci2exp([1.5 %pi])")
try
x=sci2exp([1.5 %pi])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=num2str(5)")
try
x=num2str(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max([1 5 3])")
try
x=max([1 5 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[m,k]=max([1 5 3])")
try
[m,k]=max([1 5 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[m,k]=max([1 5;7 2])")
try
[m,k]=max([1 5;7 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max([1 5;7 2],""r"")")
try
x=max([1 5;7 2],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max([1 5;7 2],""c"")")
try
x=max([1 5;7 2],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max(3,[1 5])")
try
x=max(3,[1 5])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=min([1 5;7 2])")
try
x=min([1 5;7 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum([1 2;3 4])")
try
x=sum([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
