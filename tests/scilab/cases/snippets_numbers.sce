// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","a=1e9")
try
a=1e9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=200000000")
try
a=200000000
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e-6")
try
a=1e-6
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e-7")
try
a=1e-7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.23e-5")
try
a=1.23e-5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.234e-5")
try
a=1.234e-5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5e-7")
try
a=1.5e-7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=9.99999e-5")
try
a=9.99999e-5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=0.00001234567")
try
a=0.00001234567
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1.234e-5 1]")
try
a=[1.234e-5 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1.23456e-4 1]")
try
a=[1.23456e-4 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1e-6 1]")
try
a=[1e-6 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1e-7 1]")
try
a=[1e-7 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1.5e-6 1]")
try
a=[1.5e-6 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1e10;1.5]")
try
a=[1e10;1.5]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1.5e10;100.25;-3]")
try
a=[1.5e10;100.25;-3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[0.1+1e-12;0.123]")
try
a=[0.1+1e-12;0.123]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[0.1+0.2 0.7]")
try
a=[0.1+0.2 0.7]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1+%i;2.5*%i]")
try
a=[1+%i;2.5*%i]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1+%i 1e10+1e-3*%i]")
try
a=[1+%i 1e10+1e-3*%i]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1-%i;-22.25+100*%i]")
try
a=[1-%i;-22.25+100*%i]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1:15")
try
a=1:15
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1:14")
try
a=1:14
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=(1:15)*1")
try
a=(1:15)*1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=int32(1:40)")
try
a=int32(1:40)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=int32([1:40]*100)")
try
a=int32([1:40]*100)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=-(1:20)")
try
a=-(1:20)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=lines()")
try
a=lines()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1:20;101:120]")
try
a=[1:20;101:120]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[""abcdefgh"" ""abcdefgh"" ""abcdefgh"" ""abcdefgh"" ""abcdefgh"" ""abcdefgh"" ""abcdefgh"" ""abcdefgh""]")
try
a=["abcdefgh" "abcdefgh" "abcdefgh" "abcdefgh" "abcdefgh" "abcdefgh" "abcdefgh" "abcdefgh"]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=emptystr(1,30)")
try
a=emptystr(1,30)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=100000001")
try
a=100000001
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e8+0.5")
try
a=1e8+0.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=99999999.5")
try
a=99999999.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=0.1+0.2")
try
a=0.1+0.2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1e8 1]")
try
a=[1e8 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1e8+1 1]")
try
a=[1e8+1 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[99999999.5 1]")
try
a=[99999999.5 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=-1e8")
try
a=-1e8
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=-99999999.4")
try
a=-99999999.4
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e5")
try
a=1e5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=123456")
try
a=123456
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.10")
try
a=1.10
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.123456789")
try
a=1.123456789
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.12")
try
a=1.12
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1+1e-7")
try
a=1+1e-7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1+1e-8")
try
a=1+1e-8
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1+1e-16")
try
a=1+1e-16
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1000+1e-5")
try
a=1000+1e-5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1000+1e-4")
try
a=1000+1e-4
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1000+1e-5 2]")
try
a=[1000+1e-5 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=0.1*3")
try
a=0.1*3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1-0.9")
try
a=1-0.9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=0.5+1e-9")
try
a=0.5+1e-9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e-5*3")
try
a=1e-5*3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=3e-5")
try
a=3e-5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=0.00012")
try
a=0.00012
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5e5")
try
a=1.5e5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5e8")
try
a=1.5e8
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5e-5")
try
a=1.5e-5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5e-6")
try
a=1.5e-6
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5e-8")
try
a=1.5e-8
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=12345678.5")
try
a=12345678.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.7976931348623157e308")
try
a=1.7976931348623157e308
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=4.9e-324")
try
a=4.9e-324
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e22")
try
a=1e22
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(16)")
try
format(16)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1/3")
try
a=1/3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e10/3")
try
a=1e10/3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e-5/3")
try
a=1e-5/3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1/3 100]")
try
a=[1/3 100]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e20")
try
a=1e20
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(""e"")")
try
format("e")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 2;3 4.5]")
try
a=[1 2;3 4.5]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(""v"")")
try
format("v")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(6)")
try
format(6)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1234.5678")
try
a=1234.5678
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 2.5 1/3]")
try
a=[1 2.5 1/3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=100000")
try
a=100000
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1e-3")
try
a=1e-3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(""e"",12)")
try
format("e",12)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(""v"",10)")
try
format("v",10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1.5+2*%i")
try
a=1.5+2*%i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1.5+2*%i 3]")
try
a=[1.5+2*%i 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(25)")
try
format(25)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=%pi")
try
a=%pi
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=0.1")
try
a=0.1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1/3")
try
a=1/3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","format(10)")
try
format(10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
