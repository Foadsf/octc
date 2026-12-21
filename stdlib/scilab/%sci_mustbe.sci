function %sci_mustbe(fname, k, kind, x, varargin)
  // the validation functions of an arguments block
  ok = %t; t = "value"; num = type(x) == 1 | type(x) == 8;
  select kind
  case "mustBeA" then
    c = varargin(1); t = "type"; m = "Must be in " + sci2exp(c) + ".";
    ok = or(typeof(x) == c);
    if ~ok & type(x) == 8 then ok = or(c == "int"); end
    if ~ok & type(x) == 1 then ok = or(c == "double"); end
    if ~ok & type(x) == 16 then ok = or(c == "r") & typeof(x) == "rational" | or(c == "lss") & typeof(x) == "state-space"; end
  case "mustBeMember" then
    c = varargin(1); m = "Must be in " + sci2exp(c) + "."; ok = type(x) == type(c);
    if ok then for i = 1:size(x, "*"), ok = ok & or(x(i) == c); end; end
  case "mustBeNonempty" then t = "type"; m = "Must not be empty."; ok = ~isequal(size(x, "*"), 0);
  case "mustBeInteger" then m = "Integer numbers expected."; ok = num; if ok then ok = isreal(x); end; if ok then ok = and(x == round(x)); end
  case "mustBePositive" then m = "Positive numbers expected."; ok = and(x > 0);
  case "mustBeNonpositive" then m = "Non positive numbers expected."; ok = and(x <= 0);
  case "mustBeNonnegative" then m = "Non negative numbers expected."; ok = and(x >= 0);
  case "mustBeNegative" then m = "Negative numbers expected."; ok = and(x < 0);
  case "mustBeReal" then m = "Real numbers expected."; ok = num; if ok then ok = isreal(x); end
  case "mustBeNumeric" then t = "type"; m = "Must be numeric values."; ok = num | type(x) == 5;
  case "mustBeNumericOrBoolean" then t = "type"; m = "Must be numeric values or boolean."; ok = or(type(x) == [1 4 5 6 8]);
  case "mustBeFinite" then m = "Finite numbers expected."; ok = and(~isinf(x) & ~isnan(x));
  case "mustBeNonzero" then m = "Zero are not allowed."; ok = and(x <> 0);
  case "mustBeNonNan" then m = "Nan are not allowed."; ok = and(~isnan(x));
  case "mustBeScalar" then t = "type"; m = "Must be a scalar."; ok = size(x, "*") == 1;
  case "mustBeScalarOrEmpty" then t = "type"; m = "Must be a scalar or empty."; ok = size(x, "*") <= 1;
  case "mustBeVector" then t = "type"; m = "Must be a vector."; ok = isvector(x);
  case "mustBeRow" then t = "type"; m = "Must be a row vector."; ok = isrow(x);
  case "mustBeColumn" then t = "type"; m = "Must be a column vector."; ok = iscolumn(x);
  case "mustBeSquare" then t = "type"; m = "Must be a square matrix."; ok = issquare(x);
  case "mustBeFile" then t = "type"; m = "Must be a file."; ok = type(x) == 10; if ok then ok = and(isfile(x)); end
  case "mustBeGreaterThan" then m = "Must be > " + string(varargin(1)) + "."; ok = and(x > varargin(1));
  case "mustBeGreaterThanOrEqual" then m = "Must be >= " + string(varargin(1)) + "."; ok = and(x >= varargin(1));
  case "mustBeLessThan" then m = "Must be < " + string(varargin(1)) + "."; ok = and(x < varargin(1));
  case "mustBeLessThanOrEqual" then m = "Must be <= " + string(varargin(1)) + "."; ok = and(x <= varargin(1));
  case "mustBeInRange" then
    a = varargin(1); b = varargin(2);
    m = "Must be in range [" + string(a) + ", " + string(b) + "]."; ok = and(x >= a & x <= b);
  case "mustBeSameType" then t = "type"; m = "Must be same type of #" + string(varargin($)) + "."; ok = typeof(x) == typeof(varargin(1));
  case "mustBeEqualDims" then t = "size"; m = "Must be of the same dimensions of #" + string(varargin($)) + "."; ok = isequal(size(x), size(varargin(1)));
  else
    error("Unknown validation function ''" + kind + "''");
  end
  if ~ok then error(msprintf("%s: Wrong %s for input argument #%d: %s", fname, t, k, m)); end
endfunction
