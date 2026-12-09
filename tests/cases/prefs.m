% prefs: getpref/setpref/ispref/addpref/rmpref persisted in HOME/.octave_prefs (HOME redirected to a temp dir)
home = tempname();
mkdir(home);
old = getenv('HOME');
setenv('HOME', home);
printf('%d\n', ispref('grp'));
setpref('grp', 'a', 1);
setpref('grp', {'b', 'c'}, {'text', [1 2 3]});
printf('%d %d %d\n', ispref('grp'), ispref('grp', 'a'), ispref('grp', 'zz'));
printf('%d ', ispref('grp', {'a', 'zz', 'c'})); printf('\n');
printf('%d\n', getpref('grp', 'a'));
printf('%s\n', getpref('grp', 'b'));
disp(getpref('grp', 'c'))
v = getpref('grp', 'nope', 42);
printf('%d\n', v);
s = getpref('grp');
printf('%s ', fieldnames(s){:}); printf('\n');
addpref('grp', 'd', 'new');
try
  addpref('grp', 'd', 'again');
catch err
  printf('%s\n', err.message);
end
try
  getpref('grp', 'missing');
catch err
  printf('%s\n', err.message);
end
setpref('other', 'x', {1, 'two'});
c = getpref('other', 'x');
printf('%s %d\n', class(c), numel(c));
rmpref('grp', 'a');
printf('%d\n', ispref('grp', 'a'));
rmpref('grp');
printf('%d %d\n', ispref('grp'), ispref('other'));
printf('%d\n', exist(fullfile(home, '.octave_prefs'), 'file'));
printf('%d\n', strcmp(prefdir(), home) || ischar(prefdir()));
setenv('HOME', old);
confirm_recursive_rmdir(false);
rmdir(home, 's');