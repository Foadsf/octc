% C15: nargin() of an anonymous function is negative only when
% varargin is the last parameter; elsewhere it is an ordinary input.
f1 = @(a, varargin, b) a;
f2 = @(varargin, a) a;
f3 = @(a, b, varargin) a;
assert(nargin(f1) == 3)
assert(nargin(f2) == 2)
assert(nargin(f3) == -3)
disp('ok bughunt_core_15')
