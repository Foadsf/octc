% value classes: construction, methods, copy semantics, static/constant members, operators
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_value'));
a = Account('ann', 100);
b = a.deposit(50);
disp(a.balance)
disp(b.balance)
b = deposit(b, 25);
disp(b.balance)
disp(b.history)
c = b;
c.balance = 1;
disp([b.balance c.balance])
disp(class(a))
disp(isobject(a))
disp(isa(a, 'Account'))
disp(isstruct(a))
disp(a.net)
disp(b.net)
disp(Account.FEE)
disp(a.BANK)
disp(Account.count())
x = Account.fromStruct(struct('owner', 'bob', 'balance', 5));
disp(x.describe())
disp(describe(x))
d = a + x;
disp(d.balance)
disp(a == a)
disp(a == x)
try
  y = a.withdraw(500);
catch err
  disp(err.identifier)
  disp(err.message)
end
z = a.withdraw(10);
disp(z.balance)
disp(secret(a))
disp(isprop(a, 'balance'))
disp(ismethod(a, 'deposit'))
disp(ismethod(a, 'nothing'))
disp(numel(a))
disp(size(a))
disp(isempty(a))
s = {a, b, x};
total = 0;
for k = 1:numel(s)
  total = total + s{k}.balance;
end
disp(total)
a
r = a.owner(1:2)
q = {a.history, b.history};
disp(numel(q{2}))
f = @(o) o.balance * 2;
disp(f(b))
w = a;
w.history = [1 2 3];
w.history(2) = 20;
disp(w.history)
disp(isempty(a.history))
