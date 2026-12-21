// how values of every type are displayed
mode(0)
a = 1
b = -2.5
c = 1/3
d = [1 2; 3 4.5]
e = [1/3 1e5; -2 1e-3]
f = [1e10 1]
g = 1e-10
h = %pi * 1e6
z = 3 + 4*%i
zz = [1+2*%i, 3; -%i, 0.5]
t = %t
tt = [%t %f; %f %t]
s = "hello"
ss = ["one" "two"; "three" "four"]
n = []
i8 = int8([1 -2; 100 7])
u = uint16(65535)
x = %nan
y = [%inf -%inf %nan 1]
p = 1 + 2*%s + 3*%s^2
q = [%s 1-%s; 2 %s^2]
r = 1/(1+%s)
l = list(1, "two", [1 2 3], %t)
st = struct("name", "octc", "size", [3 4], "tags", ["a" "b"])
ce = {1, "two"; [1 2 3], %f}
sp = sparse([1 2; 2 1; 3 3], [1.5; -2; 3])
f1 = sin
v = (1:25)/7
w = 1:30
col = [0.001; 1000.5; -3]
disp(d, s)
disp("text")
disp([1.5 2.5])
1:5;
ans
"abc" + "def"
2 + 3
[]
format(16)
%pi
c
format("e", 12)
%pi
format("v", 10)
%pi
