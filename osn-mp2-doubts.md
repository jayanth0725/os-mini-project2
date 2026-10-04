Mini Project 2: Answers

    Answers to your sloppy aah questions
    Format: Answer: [XX] <answer>
    Guide:
    [GB]: Gautam
    [SG]: Shubham
    [NN]: Nan
    [AD]: Advait
    [TA]: Tatva
    [VR]: Veena
    [DB]: Devansh
    [KG]: Kartik
    [KR]: Kausheya
    [LJ]: Laveena
    [MB]: Manav
    [MS]: Sami
    [MN]: Mohit
    [SJ]: Samyak
    [SK]: Shivek
    [SH]: Shardul
    [SS]: Swam

Q1. [General]

Doubt: Is this one gonna be easier?

Answer: [NN] Absolutely not lock in son
Q2. [Part A]

    Are we expected to support city names containing spaces, e.g. New York? If yes, should we URL-encode the city name ourselves (e.g. New%20York) when constructing the HTTP request target, or can we assume the city argument will not contain spaces? (Or will cities with spaces be inputted as "New York")

[GB] Yes, you'll have to URL-encode city names. The writeup will be updated. When typing in the name of the city in the terminal, use quotes or a backslash if the city name has spaces.
Q3. [Part A]

    The timeout window of 10 seconds(or our choice) is it for each response or the whole program that is does the whole tempest program only runs the network send and recv part for 10 sec or if there are muliple responses sent does it wait 10 sec for each responses

[GB] What do you mean by multiple responses being sent? It's a single HTTP request and response. setsockopt lets you set two kinds of timeouts, one at the TCP packet level and one at the application level. You should implement timeout at the application level and read up on the difference between the two.
Q4. [Part A]

    What error message to print when there is only one argument ?

[GB] Your choice. Just document it in your README make sure the program exits with a non-zero status.
Q5. [Part A]

    Does the timeout timer start before or after sending the initial HTTP request? I.e Is it (sendall(), start timer, poll() to recieve) or (start timer, sendall(), poll() to recieve)? Here sendall() is just a wrapper function to repeatedly call send(), please also clarify whether the timer would start after the first send() request or after the entire body has been sent (if applicable).
    Just to clarify, it's a running timer that will be reduced after each poll() loop, not a constant timer for each poll call.

[AD] Start the timer, then sendall(), then poll to recieve. 10s is for the entire request, not just the recieve side.
Q6. [Part A]

    How do we detect an invalid location? Is it only by observing the HTTP response from the wttr.is server or also based on regex filters of the value provided in argv? Also, if –raw is provided in the wrong position, does that come under the "invalid location" error path?

[AD] Detect invalid locations from the response. As for the second part, you can document these choices in the README.
Q7. [Part A]

    The server wttr.is in some cases does not detect that a city does not exist, for eg. I tried noSuchCity and it gave the weather report with 200 OK, so how then should we detect invalid locations? Based on servers respone not being 200?

[AD] Use the HTTP status code as your primary signal. wttr.is's geocoding may not be reliable and you are not expected to work around this.
Q8. [Part A]

    As per your answer to Q2, cities can contain space, but there is another requirement(3) for showing 'tempest: too many arguments' if more than one argument specified, but since city can now contain spaces, both requirements don't fit together, so do we need allow as many arguments, club em together under same city and check validity of city?

[GB] City names with spaces must be enclosed in quotes or escaped with a backslash. In general, if you want to supply command-line arguments with spaces, this is how you do it.
Q9. [Part A]

    In the References section for Networking, it mentions 'RFC 7230 sections 3.1 to 3.3, for HTTP message syntax and chunked encoding'. However, when querying the live wttr.is endpoint directly, the server responds with a Content-Length header and Connection: close, rather than using Transfer-Encoding: chunked. For tempest, are we explicitly required to implement a parser for chunked transfer encoding, or is it sufficient to handle just Content-Length and Connection: close?

[GB] It suffices to just handle content length. There is no point handling chunked transfer because wttr.is doesn't respond like that anyway.
Q10. [Part B]

    Is it required to show all the not currently happened rounds as full *s or can we just print the rounds that have happened? also should we clear the discovery list from the terminal everytime we print the latest one?

[GB] You can print the number of rounds that have happened. A good UX practice would be to print the number of rounds remaining too. The discovery list must be cleared every time the new one is printed.
Q11. [Part B]

    Do we have to hardcode the discovery udp port because there is no mention in the writeup about how the broadcast is supposed to reach the other player who is listening

[GB] This is up to you to figure out. It's not a matter of specification.
Q12. [Part A]

    What is the expected behavior and output of tempest <city> –raw when the requested city is invalid?
    Specifically:

        Should it treat the invalid location as an error—printing tempest: invalid location to stderr and exiting with code 1 without printing the raw HTTP response?
        Or should the –raw flag take precedence and print the raw HTTP request and response (including headers) to stdout? If so, what should the exit code be?

[GB] The --raw flag must take precedence.
Q13. [Part A]

For implementing timeout are we restricted to epoll or select or can we use alarm()?

[AD] You cannot use alarm().

    Allowed networking API: Only the raw POSIX sockets interface: socket, bind, listen, accept, connect, send, sendto, recv, recvfrom, setsockopt, getsockopt, getaddrinfo, shutdown, close, and poll, select or epoll.

Q14. [General]

    What's the policy on taking snippets of code from the references (it's licensed to the public domain)?

[GB] Not allowed. You're writing networking code for the first time, so we expect you to write even the basics by hand.
Q15. [Part A]

    (Clarification for answer to question 5) Should the timer start before or after the connect() call?

[AD] Before connect()
Q16. [Part A]

    For the –raw flag output, the writeup example shows > and < prefixes before the headers, similar to curl -v. Are we required to manually format our output to include these > and < prefixes line-by-line, or should we literally just print the raw HTTP string exactly as it is received from the socket without any prefixes?

[AD] Just dump the raw response as recieved.
Q17. [Part A]

    when –raw flag is given only http response shd be printed right not our http req? in example it says <your http req> then response but then the 8th point says only response

[GB] It didn't say only the response, it said the exact response. So yes, you need to print both the request and the response.
Q18. [Part B]

    Since we need to print the discovery list everytime a udp request is recieved can we use termios to carry over whatever has been typed so that there is continuity in the actual input procedure?

[GB] Since it's POSIX-compliant, you may proceed with termios. Although you can achieve the same thing with ANSI escape sequences. Be prepared to answer questions in the viva about your termios code.
Q19. [Part B]

Since we have to brodcast every 2 sec can we use a timerfd, when ever timerfd event happends we send udp brodcast

[AD] Yes, you can use it.
Q20. [Part B]

Do we have to ensure that the mastermind is playing fair that is they are sending the correct number of X O and -

[VR] Yes.
Q21. [Part A]

Is our program supposed to run by tempest <arguments> or ./tempest <arguments>. Are both valid?

[VR] Both are valid. Document changes in your readme.md.
Q22. [Part A]

We can edit the make file to use different sources files right?

[VR] Yes, you can. Although I don't see any reason to change it, since the current Makefile should already pick up all your ource files by default.
Last changed by 
 
OSN M26
Operating Systems and Networks, Monsoon 2026
