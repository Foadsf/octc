% handle classes: aliasing, inheritance, super calls, dispatch, accessors
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_handle'));
root = Node('root', 1);
a = Leaf('a', 2);
b = Leaf('b', 3);
root.add(a);
add(root, b);
disp(root.count())
disp(root.describe())
disp(a.describe())
disp(describe(b))
alias = root;
alias.value = 99;
disp(root.value)
disp(root.label)
try
  root.value = 'bad';
catch err
  disp(err.identifier)
  disp(err.message)
end
disp(root.value)
disp(class(a))
disp(isa(a, 'Node'))
disp(isa(a, 'handle'))
disp(isa(root, 'Leaf'))
disp(a.created < b.created)
[x1, x2, x3] = a.multi(3);
disp([x1 x2 x3])
kids = root.children;
for k = 1:numel(kids)
  printf('%s ', kids{k}.name);
end
printf('\n');
kids{1}.name = 'renamed';
disp(a.name)
objs = {root, a, b};
for k = 1:numel(objs)
  disp(objs{k}.kind())
end
disp(ismethod(a, 'describe'))
disp(isprop(a, 'weight'))
disp(isprop(a, 'name'))
p = properties(a);
disp(p')
m = methods('Leaf');
disp(m')
c = a;
delete(c);
disp(Node.tick())
a2 = Leaf('z', 1);
a2
n = numel(root.children);
disp(n)
root.children{2}.value = 7;
disp(b.value)
