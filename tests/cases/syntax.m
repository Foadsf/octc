1;
# syntax.m - lexical and syntactic corner cases of the Octave language
%{
  block comment: none of this is code
  x = error('not executed');
%}
function bump()
  global COUNTER
  COUNTER = COUNTER + 1;
endfunction

global COUNTER
COUNTER = 0;
bump(); bump(); bump();
printf("COUNTER=%d\n", COUNTER);

[t, l] = lib_helper([1 2 3 4]);
disp(l)
[t2, l2] = lib_helper([5 5], 'total');
disp(l2)

a = [1 -2]          % two elements
b = [1 - 2]         % one element
c = [1 , 2
     3 , 4]
v = [1 2 3];
w = [v' v']
x = v.'
s = "tab\there"
q = 'it''s'
y = 1 + ...
    2 + ...
    3
z = 10;
z += 5; z -= 3; z *= 2; z /= 4
z++;
z
if z != 7, disp('ne works'), endif
if ~(z == 7) disp('tilde works'); end
k = 0;
while k < 2
  k = k + 1;
endwhile
disp(k)
format long
p = pi
format short
p = pi
m = magic(4);
disp(m(min(end, 2), end))
disp(m(end, min(end, 9)))
r = m(end-1:end, 1)'
st(3).name = 'third';
disp(size(st))
disp(isempty(st(1).name))
st(2).name = 'second';
names = {st.name};
printf("[%s]", names{:}); printf("\n");
nest.a.b.c = 1;
nest.a.b.d = 'deep';
disp(nest.a.b.d)
cellv = {1, {2, {3, 'inner'}}};
disp(cellv{2}{2}{2})
A = zeros(2);
A(:) = 1:4
A(2, :) = []
B = eye(2) * 3;
B(3, 3) = 9
lst = {};
lst{end+1} = 'a';
lst{end+1} = 'b';
disp(numel(lst))
f = @(varargin) nargin_like(varargin{:});
function n = nargin_like(varargin)
  n = nargin;
end
disp(f(1, 2, 3))
mat = [1, 2; 3, 4];
disp(mat(end))
val = mat(2, end) * 10
e = isrow([1 2 3]) && iscolumn([1; 2])
flags = [true, false] | [false, false]
disp(xor(true, false))
str = ['abc', 'def'; 'ghi', 'jkl']
neg = -[1 2]'
tr = [1 2; 3 4]'
emptystr = isempty('')
num = 1e3 + 0.5e1 + .5
hexv = 0x1F
cplx = 3 + 2i
1;
x = 3; x(2) = 7
