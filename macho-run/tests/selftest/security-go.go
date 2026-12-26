// Fetches each URL and prints the result, or what Go makes of the error of Security. crypto/x509 calls Security for
// every certificate that is not checked with roots of the program.
package main

import (
	"crypto/x509"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
)

func main() {
	for _, url := range os.Args[1:] {
		response, err := http.Get(url)

		if err == nil {
			body, _ := io.ReadAll(response.Body)
			response.Body.Close()
			fmt.Printf("%d %s", response.StatusCode, body)
			continue
		}

		var host x509.HostnameError
		var invalid x509.CertificateInvalidError
		var authority x509.UnknownAuthorityError

		switch {
		case errors.As(err, &host):
			fmt.Println("another host")
		case errors.As(err, &invalid) && invalid.Reason == x509.Expired:
			fmt.Println("expired")
		case errors.As(err, &authority):
			fmt.Println("unknown authority")
		default:
			fmt.Println(err)
		}
	}
}
