// Shared by dlfcn-cxx.cpp and dlfcn-cxx-lib.cpp: weak definitions in both images.
inline int& shared_counter() {
  static int c;
  return c;
}
template <class T> struct Holder {
  static T value;
};
template <class T> T Holder<T>::value;
