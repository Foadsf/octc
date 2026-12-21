mode(0)
a = int8(100) + int8(100)
b = uint8(250) + 10
int32(7) / int32(2)
int32(-7) / int32(2)
int16(5) * 2.7
double(int8(5)) / 2
c = int8([1 2 3; 4 5 6])
c'
c(2, :)
sum(c)
max(c)
c .* c
c > 2
typeof(c)
inttype(int32(1))
uint8(3) - uint8(5)
bitand(12, 10)
bitor(12, 10)
bitxor(12, 10)
int32(12) & int32(10)
modulo(int32(17), int32(5))
int8(5) == 5
iconvert(300, 11)
uint8(-1)
int32(2)^10
abs(int8(-5))
zeros(2, 2) == int8([0 1; 0 0])
[int8(1) int8(2)]
b1 = [%t %f %t];
sum(b1)
~b1
b1 + b1
bool2s(b1)
find(b1)
or(b1), and(b1)
b1 & [%t %t %f]
%t + 1
